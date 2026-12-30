#pragma once

// Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own": "Arena 4, 8 or 12 loads the
// boss's own stage on both PCs, with its phases, adds and holds as in solo"). The pure part: which bosses an online run
// fights (the rest stay champion fights), the champion a boss arena falls back to, and the check that the guest's PC sees
// the boss: "A boss the guest's PC doesn't see moving within 15 s turns into that arena's champion fight, and both logs say
// so." No game or network calls here; the adapter's online arena runs them (online_stage_engine_combat.inc).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "boss_holds.h"
#include "online_arena_over.h"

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
    // It fights from where it stands: the guest's PC seeing it there is all there is to see (2026-12-21, Uroboros Aheri, the
    // user: "after dealing a bit of damage it despawns and a champion stand-in appears": she hangs in her cEm42ActWait, her
    // cores and tentacles do the moving, and the 15 s for "seen moving" ran out on a boss both PCs were shooting at).
    bool stands = false;
};
// The rest of the bosses (2026-12-10, the order's NEXT): Jill joins the four, her tuning run by the host as solo's. The last
// ones (2026-12-11, the Online: Next Moves workshop: "Uroboros Aheri at arena 8 ..., Uroboros Wesker at 12 ..., then Wesker's
// finale"): the two Weskers join, their phases run by the host (HostPhases) and their copies kept by the guest's PC
// (GuestKeepsLastHealth, TransformWatch, the gunfire and form rules on both PCs); Aheri joins with her death refused and her
// corpse as her fall (CountsAtLastPoint, below).
inline constexpr std::array<Boss, 9> kBosses{{
    {103, "uEm40", "Uroboros", true, "its brain released on the host as solo's (WakeUroboros), its grabs let go as solo's"},
    {304, "uEm43", "U-8", true, "its catch-kill turned into a plain attack on the host as solo's (TameBossKills)"},
    {108, "uEm44", "Popokarimu", true, "the game's own fight; no script of the mod's"},
    {308, "uEm41", "Uroboros Mkono", true,
     "the game's own fight from its trigger, its grabs let go as solo's; its full-health refill lifted on both PCs (2026-12-11)"},
    {511, "uEm42", "Uroboros Aheri", true,
     "her parts are the host's (her slime maker and her cores' health run only where game work +0x574 == +0x578, the slime "
     "announced as any enemy: 0x008BE6D0, 0x008BF0B0); her cores out after core_wait and each break's core_break_damage on "
     "the host as solo's (DriveAheri); her own death (0x008C0ED0: the story's flags, a fade, her removal) refused on both PCs, "
     "her last point kept on both, counted dead at it and laid down as the game's corpse (cEm42ActDeadLock); her slimes', "
     "tentacles' and breaks' rounds as solo's, each PC's for its own player (OwnDrop; 2026-12-22)",
     true},
    {309, "uEm84", "Jill", true,
     "her tuning on the host as solo's (DriveBossTuning: her tables, armour, kicks, sweeps, dodges and jumps down; her hit "
     "rules), her rescue refused on both PCs"},
    {508, "uEm82", "Uroboros Wesker", true,
     "his phase on the host as solo's (HostPhases: kept at his last point, down into his transformation, its flags cleared, "
     "his second form taken); the guest's PC keeps its copy's last point while a phase is left, clears the transformation's "
     "flags when its copy leaves it and takes the form too; body shots reach him on both PCs (his hit check's refusal lifted "
     "for the boss's unit on each); his drill's kill and his last fall as solo's (boss_holds.h)"},
    {506, "uEm81", "Wesker", true,
     "the finale after a beaten Uroboros Wesker (13th with both alternates); his two phases on the host as solo's, their adds "
     "the online director's, Uroboros Mkono among them since 2026-12-22 (BossAdd); counted dead at his last point (his own hits stop there) "
     "and his Shrink started as his fall"},
    // Nemesis (desk nemesis-as-a-boss, 2026-12-25: "Online in the same build: the host's mod decides"): his hidden arena 128 on
    // Public Assembly at night (EconomyConfig::Nemesis key); since 2026-12-28 the Raccoon City Cemetery (fan_key) too when both
    // PCs have its fan map (online_boss_runtime.inc OnlineBossStages, fan_maps_runtime.inc OnlineNemesisFanKey).
    {128, "uEm23", "Nemesis",  true,
     "the Gatling Majini's class in his mod's look (each PC wears it when its own mods folder has it, else the Gatling Majini); "
     "his acts, knees, rockets and hunt on the host (nemesis_fight.inc), the laser, blasts and supply case on the guest's PC "
     "from the host's RMN1 message (online_nemesis.h)"},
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
// Whether the boss of `unitClass` fights from where it stands (Boss::stands).
inline bool StandsStill(std::string_view unitClass) {
    return std::any_of(kBosses.begin(), kBosses.end(), [&](const Boss& b) { return b.stands && unitClass == b.unit_class; });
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
// Whether that is enough: it moving, or, for a boss that `stands` (Boss::stands), it being there.
inline bool SeenEnough(Seen seen, bool stands) { return seen == Seen::Moving || (stands && seen == Seen::Standing); }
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

// The host's check from the boss's spawn: Seen once the guest reports that unit moving (one that `stands`: there at all),
// FallBack when kSightSeconds pass without it. Its verdict stays.
enum class Verdict { Off, Waiting, Seen, FallBack };
class SightCheck {
public:
    void Start(double now, std::uint16_t id, bool stands = false) {
        since_ = now;
        stands_ = stands;
        id_ = id;
        verdict_ = id ? Verdict::Waiting : Verdict::FallBack;
        last_ = Seen::None;
    }
    void Clear() { *this = {}; }
    Verdict Observe(double now, Seen seen, std::uint16_t id) {
        if (verdict_ != Verdict::Waiting) return verdict_;
        if (id == id_) last_ = seen;
        if (id == id_ && SeenEnough(seen, stands_)) verdict_ = Verdict::Seen;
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
    bool stands_ = false;
    Verdict verdict_ = Verdict::Off;
    Seen last_ = Seen::None;
};

// --- the boss after its death (2026-12-10, the order's NEXT) -------------------------------------------------------------
// Online the arena ends when the host counts the boss's death, and the match goes on under the results and the shop. A boss
// that fights on at zero health would fight on there: Jill and Popokarimu after damage that was no hit, Uroboros Mkono with
// the story's 32767 (boss_holds.h kScriptedFalls), the Uroboros and U-8 after damage that was no hit (kOwnDeathFalls,
// 2026-12-25). A death that starts the story's scene (the Uroboros' cEm40ActDead) sets
// the application's event flags, which held solo's next stage until they were cleared (2026-11-23). So the host does for its
// own unit what solo does (mod.cpp DriveBossFall, ClearDeadBossFlags): its fall if it has begun none, the fall again when it
// attacks, and the flags cleared while the match lasts; the guest's PC clears its own flags once its copy is dead. Only while
// the game lists the unit: one the game has let go is never acted on again.
// GaveUp (2026-12-25): kBossFallSeconds passed and no fall could be started; from then the boss is no falling one
// (Falling), and the arena's end holds it still with the other leftovers (online_arena_over.h).
enum class AfterDeath { Nothing, FellByItself, Fall, Refall, GaveUp };
inline bool OwnDeathFall(const ScriptedFall* fall);  // below: a fall that is the boss's own death (kOwnDeathFalls)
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
    // Whether it is a falling boss the arena's end leaves alone (online_arena_over.h Unit::bossFalling): fallen (or dying by
    // itself), or its fall still to come. One whose fall could not be started (GaveUp) is not.
    bool Falling() const { return unit_ != 0 && (fell_ || !over_); }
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
            // kMaxRefalls times); an own death (the Uroboros', U-8's: none of their attacks is named Atk) also a grab or an attack
            // that is no death (online_arena_over::FightsOn; the second read, 2026-12-25).
            if (fall == nullptr || refalls_ >= kMaxRefalls) {
                over_ = true;
                return AfterDeath::Nothing;
            }
            const bool fightsOn = OwnDeathFall(fall) && !FallingByItself(current) && online_arena_over::FightsOn(current);
            return RefallDue(current, refalls_) || fightsOn ? AfterDeath::Refall : AfterDeath::Nothing;
        }
        switch (BossFallStep(fall, now - diedAt_, current)) {
            case FallStep::Late:
                over_ = true;  // kBossFallSeconds without a fall that could be started: no more asks, held still from here
                return AfterDeath::GaveUp;
            case FallStep::Wait:
                return AfterDeath::Nothing;
            case FallStep::ItsOwn:
                fell_ = over_ = true;  // a class with no fall known (OnlineFall): left to its own death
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

// --- a boss's phases online (2026-12-11, the Online: Next Moves workshop: the two Weskers) ---------------------------------
// The adds a boss's phases call online: every one since 2026-12-22 (the Online: the same run as solo workshop's B: "Wesker's
// finale brings Uroboros Mkono"); until then a boss among them stayed out. His phases call Town Majini, Base Majini, the Big
// Man, Armoured Majini and Uroboros Mkono, which both PCs load with his stage (Mkono with his home's archives).
inline bool PhaseAddOnline(std::string_view unit_class) { return !unit_class.empty(); }

// A boss's add that is a boss itself (Uroboros Mkono in Wesker's arena; solo's mod.cpp QueueAddFall, TameAddDeaths): its
// health its own (rm::FindBossAdd: 10000), its full-health refill lifted and its last point kept on both PCs (hooks_combat
// SetBossAddUnits), so the game never begins its death, the Uroboros' story scene that takes the camera. The host counts it
// dead at its last point once its health has settled (its first updates still write the class's own), and each PC sends its
// own unit into the floor and takes it away (the guest's copy at its last point, as the host's goes).
inline bool BossAdd(std::string_view unit_class) { return unit_class == "uEm41"; }
inline constexpr double kBossAddSettle = 3.0;
inline bool BossAddCountsDead(int hp, int max, double sinceSpawn) { return max > 0 && hp <= 1 && sinceSpawn >= kBossAddSettle; }
inline bool BossAddCopyGoes(int hp, int max) { return max > 0 && hp <= 1; }

// An add left standing after its champion or its boss fell (2026-12-22, the workshop's B: "the rescue for a stuck last
// champion add"): the fall's adds go first (each given its last health every 2 s), then the fall counts; one still in the
// arena kAddsGoneWait after the first try (its damage refused, stuck in a grab, unreadable) is counted and taken away, so
// the arena can end.
inline constexpr double kAddsGoneWait = 8.0;
inline bool TakeStuckAdd(double firstFellAt, double now) { return firstFellAt >= 0.0 && now - firstFellAt >= kAddsGoneWait; }

// Uroboros Aheri's rounds online (2026-12-22, the workshop's B: "Aheri drops ammo"): each PC watches her slimes, tentacles and
// core breaks itself and gives its own player solo's share. A slime's or a tentacle's is the nearer player's as solo's; each
// PC asks whether its own player is that one, with kDropMargin to spare so that two views a little apart give it to both
// players rather than to neither. A partner who is down, or not there, takes nothing.
inline constexpr float kDropMargin = 100.0f;  // 1 m
inline bool OwnDrop(float own, std::optional<float> partner) { return !partner || own <= *partner + kDropMargin; }

// Jill's target and dodge checks use the same live run seats. Offline keeps its two native slots.
inline unsigned FightSeats(bool online, int players, unsigned fallen) {
    if (!online) return 3u;
    return players >= 2 && players <= 4 ? ((1u << players) - 1u) & ~fallen : 0u;
}

// Group PCs compare the same run seats. A true tie goes to the first seat, with downed players omitted.
inline int NearestDropSeat(const std::array<std::optional<float>, 4>& distances) {
    int nearest = -1;
    for (int seat = 0; seat < 4; ++seat) {
        if (distances[seat] && (nearest < 0 || *distances[seat] < *distances[nearest])) nearest = seat;
    }
    return nearest;
}

// Group awards are host decisions. A guest receives only its own cumulative slime/tentacle counts
// and rolls ammunition from its own bag. A repeated heartbeat or a lost intermediate one is harmless.
using AheriCounts = std::array<std::uint16_t, 2>;
struct AheriAwards {
    std::uint64_t epoch = 0;
    std::array<AheriCounts, 4> counts{};
    int Award(std::uint64_t arena, const std::array<std::optional<float>, 4>& distances, bool tentacle) {
        const int seat = NearestDropSeat(distances);
        if (!arena || seat < 0) return -1;
        if (arena != epoch) { *this = {}; epoch = arena; }
        auto& total = counts[seat][tentacle ? 1 : 0];
        if (total < UINT16_MAX) ++total;
        return seat;
    }
    AheriCounts ForGuest(std::uint64_t arena, int seat) const {
        return epoch == arena && seat > 0 && seat < 4 ? counts[seat] : AheriCounts{};
    }
};
struct AheriReceipt {
    std::uint64_t epoch = 0;
    AheriCounts given{};
    template<class Grant>
    void Apply(std::uint64_t arena, AheriCounts totals, Grant&& grant) {
        if (!arena) return;
        if (epoch != arena) { *this = {}; epoch = arena; }
        for (int kind = 0; kind < 2; ++kind) {
            // Bound work per tick even if a large count comes in at once.
            for (int n = 0; n < 8 && given[kind] < totals[kind]; ++n) {
                ++given[kind];
                grant(kind == 1);
            }
        }
    }
};

// The name of an action spec ("name" or "name#n").
inline std::string_view ActionName(std::string_view spec) { return spec.substr(0, spec.find('#')); }

// One phase as the host starts it (RunController::BossWouldDie): its down, its rise and its health then.
struct PhaseDown {
    int index = 0, count = 0;  // 0-based, and the boss's phases in all
    double seconds = 0.0;      // BossPhase::down_seconds
    std::string downAction, riseAction;
    bool transform = false;    // BossPhase::transform: the story's transformation plays while down
    int hp = 0;                // its health when it gets up
};
inline constexpr double kTransformSeconds = 20.0;  // a transformation never holds a down longer (solo's DriveBossDown)
inline constexpr double kKeepDownEvery = 0.4;      // the down action started again at most this often

// What the host does for its boss this tick (HostPhases::Step).
enum class PhaseStep {
    Nothing,
    GoDown,     // at its last point with a phase left: start the phase (BossWouldDie) and put it down (WentDown)
    HoldDown,   // down: keep its last point
    KeepDown,   // down, but doing something else: its down action again (KeptDown), and its last point
    Rise,       // the down is over: its health, its rise action, the form (Rose)
    CountDead,  // no phase left and at its last point, where its own hits stop (Wesker's): its health to 0, counted dead
};
inline const char* PhaseStepText(PhaseStep s) {
    switch (s) {
        case PhaseStep::Nothing: return "nothing";
        case PhaseStep::GoDown: return "go down";
        case PhaseStep::HoldDown: return "hold down";
        case PhaseStep::KeepDown: return "keep down";
        case PhaseStep::Rise: return "rise";
        case PhaseStep::CountDead: return "count dead";
    }
    return "?";
}

// The host's own boss as solo's BossDown (mod.cpp BossGoesDown, DriveBossDown), for a boss with phases (MapBoss phases): with
// a phase left it keeps its last health point (hooks_combat SetBossKeepsLastHealth); at it, it goes down instead of dying,
// for down_seconds (a transformation: while the story's transformation plays, at most kTransformSeconds), then gets up with
// the phase's health and its rise action while the director brings the phase's adds. With none left, a boss at its last
// point is dead (solo's DetectEnemyDeaths counts a boss at 1). The unit's actions reach the guest's PC by the game's own
// action messages (engine::StartAction, net flag 0).
class HostPhases {
public:
    void Reset() { *this = {}; }
    bool down() const { return down_; }
    const PhaseDown& phase() const { return phase_; }
    double downAt() const { return downAt_; }
    bool transformSeen() const { return seen_; }

    // `phased`: its map gives it phases; `hp` its health now; `phasesLeft` the run's (BossPhasesLeft); `action` its action.
    PhaseStep Step(double now, bool phased, int hp, int phasesLeft, std::string_view action) {
        if (!phased) return PhaseStep::Nothing;
        if (!down_) {
            if (hp <= 1 && phasesLeft > 0) return PhaseStep::GoDown;
            if (hp == 1 && phasesLeft <= 0) return PhaseStep::CountDead;
            return PhaseStep::Nothing;
        }
        const std::string_view downName = ActionName(phase_.downAction);
        if (phase_.transform) {
            // The story's transformation plays to its own end (its end clears the flags its start set); never cut short, never
            // started again; at most kTransformSeconds.
            if (!downName.empty() && action == downName) seen_ = true;
            const bool done = seen_ && action != downName;
            if ((!done || now < until_) && now - downAt_ < kTransformSeconds) return PhaseStep::HoldDown;
            ranOut_ = !done;
            return PhaseStep::Rise;
        }
        if (now < until_) {
            // Kept down: anything but its down action or a hurt reaction gives way to it.
            if (!downName.empty() && action != downName && action.find("Dmg") == std::string_view::npos && now - keptAt_ >= kKeepDownEvery)
                return PhaseStep::KeepDown;
            return PhaseStep::HoldDown;
        }
        return PhaseStep::Rise;
    }
    // GoDown done: the phase BossWouldDie started, and whether its down action started (a transformation's refused: nothing to
    // wait for but its seconds).
    void WentDown(double now, PhaseDown phase, bool downStarted) {
        phase_ = std::move(phase);
        down_ = true;
        downAt_ = keptAt_ = now;
        until_ = now + phase_.seconds;
        seen_ = phase_.transform && !downStarted;
        ranOut_ = false;
    }
    void KeptDown(double now) { keptAt_ = now; }
    // Rise done (its health set, its rise action asked for). Whether its transformation ran out (kTransformSeconds) stays in
    // ranOut() until the next down.
    void Rose() { down_ = false; }
    bool ranOut() const { return ranOut_; }

private:
    PhaseDown phase_;
    bool down_ = false, seen_ = false, ranOut_ = false;
    double downAt_ = 0.0, until_ = 0.0, keptAt_ = 0.0;
};

// The guest's PC keeps its copy of a phased boss at its last point for the whole of its own fight (the host's boss bar shows
// it: its `phase` of `phases`, phases = its MapBoss phases + 1): the game's own enemy death at 0 marks a unit dead (+0x18DC bit
// 0x80) and turns every later hit on it away (hooks_combat g_lastHealthBoss), and nothing raises the copy's health again (the
// host's rise is a write on its own unit), so a copy that reached 0 on the guest's PC would take none of its player's shots
// for the rest of the fight. Its death is the host's to count (the second read, 2026-12-20: kept only while a phase was left,
// the guest's first hit after the last rise could mark it dead).
inline bool GuestKeepsLastHealth(int phase, int phases) { return phases > 1 && phase >= 1; }
// Whether `action` is one of the phases' down actions.
inline bool InPhaseDown(std::string_view action, const std::vector<std::string>& downActions) {
    for (const auto& spec : downActions)
        if (!spec.empty() && action == ActionName(spec)) return true;
    return false;
}

// Uroboros Wesker's transformation as the guest's PC sees its copy play it (cEm82ActStageChange: its start sets the
// application's event flags 0x100000|0x80000000|0x20000000 and 0x200, its exit clears them; 0x0092C6A0, 0x0092C990): once
// the copy has left it, the flags are cleared if anything left them set (solo's ClearTransformFlags) and the copy takes the
// second form if it has not (solo's TakeSecondForm). True once for each time it played.
inline constexpr std::string_view kTransformAction = "cEm82ActStageChange";
class TransformWatch {
public:
    void Reset() { *this = {}; }
    bool Observe(std::string_view action) {
        if (action == kTransformAction) {
            in_ = true;
            return false;
        }
        if (!in_ || action.empty()) return false;
        in_ = false;
        ++ended_;
        return true;
    }
    bool in() const { return in_; }
    int ended() const { return ended_; }

private:
    bool in_ = false;
    int ended_ = 0;
};

// --- Uroboros Aheri online (2026-12-20, the Online: Next Moves workshop's o-bosses: "Uroboros Aheri at arena 8 (her cores,
// slimes and tentacles on both PCs)") -------------------------------------------------------------------------------------
// Her fight is the game's own co-op fight (the story's s511 is played by two): her slime maker and her cores' health run on
// the host and reach the guest's PC as any enemy's. Her death is the part an online arena cannot let play: its start
// (cEm42ActDead, 0x008C0ED0) sets the application's event flags 0x100000|0x80000000 and 0x200 and the story's progress, its
// update fades the screen out (0x008BF3D0, the fader at 0x011E8804) under the results, and its end (slot 8, 0x008BF5D0,
// which the action step runs whenever she leaves it) marks her for removal (+0x14 = 3), the removal solo's crash at
// 0x007F3B4B read a dangling core's network id in. So online she never begins it: the request is refused on both PCs (the
// hooks' ChangeAction, RefusedDeath), her last health point is kept on both (her copy too), and at it the host counts her dead
// (or at once, when the game asks for her death with health left: the rocket's one shot, as solo's DetectEnemyDeaths). Her
// fall is cEm42ActDeadLock (0x008C1F70): the corpse the game itself keeps, her dead mark and her cores', their gauges
// emptied, the dead colour; no flags, no fade, no removal, an empty update and end (0x008BDFB0, 0x00A75400). Started on the
// host, it reaches the guest's copy by the game's own action message.
inline constexpr std::array<std::string_view, 1> kLastPointBosses{"uEm42"};
inline bool CountsAtLastPoint(std::string_view unitClass) {
    return !unitClass.empty() && std::find(kLastPointBosses.begin(), kLastPointBosses.end(), unitClass) != kLastPointBosses.end();
}
// The deaths refused online (an action's class name as the unit's action table gives it).
inline constexpr std::array<std::string_view, 1> kRefusedDeaths{"cEm42ActDead"};
inline bool RefusedDeath(std::string_view actionClass) {
    return !actionClass.empty() && std::find(kRefusedDeaths.begin(), kRefusedDeaths.end(), actionClass) != kRefusedDeaths.end();
}
// Her fall online: the corpse, at once (an attack gives way to it again, as any fall's: DeadBoss).
inline constexpr ScriptedFall kAheriCorpse{"uEm42", "cEm42ActDeadLock", 0.0};
// The bosses a killing hit gives their death, but who fight on at zero health from damage that was no hit (Discord
// 1585799777956790304, "Cheating Uroboros", MrPatriot, 0.4.0a): on 2026-12-25 00:19:17 a Plague poison's tick (the mod's
// own damage, the game's SubHp) took the host's Uroboros to 0 of 24000; the host counted it beaten and opened the stage's
// end, and the Uroboros, no death begun, fought on under it: the host's Rebecca knocked down 5 s later, the guest's Sheva
// held in its near grab from 00:19:27 until her health was gone at 00:19:40. Solo's zero-health net gives such a boss its
// own death 1 s on (mod.cpp DriveZeroHealth once the boss's unit is let go: "uEm40 ... still in cEm40ActSunnySideUpLoop 1 s
// at zero: cEm40ActDead started", 2026-12-10; "uEm43 ... still in cEm43ActDownEnd 1 s at zero: cEm43ActDie started",
// 2026-12-15); online that net runs on no run and the beaten boss was left to a death that never came. So online their own
// death is their fall, as the Uroboros' is Uroboros Mkono's: a killing hit's starts at once (FellByItself), damage that
// was no hit has it started 0.3 s on. Solo keeps its net.
inline constexpr ScriptedFall kOwnDeathFalls[] = {
    {"uEm40", "cEm40ActDead", 0.3},
    {"uEm43", "cEm43ActDie", 0.3},
};
inline const ScriptedFall* OnlineFall(std::string_view unitClass) {
    if (unitClass == kAheriCorpse.cls) return &kAheriCorpse;
    if (const ScriptedFall* fall = FindScriptedFall(unitClass)) return fall;
    for (const ScriptedFall& f : kOwnDeathFalls) {
        if (unitClass == f.cls) return &f;
    }
    return nullptr;
}
inline bool OwnDeathFall(const ScriptedFall* fall) {
    for (const ScriptedFall& f : kOwnDeathFalls) {
        if (fall == &f) return true;
    }
    return false;
}
// A standing player's action that is one of boss `cls`'s own events on them: "c" + the class without its "u", a word, and
// "_PL" or "_Pl" at its end (the Uroboros' cEm40ActNearCatch_PL and the escape from it, U-8's cEm43ActShakeAttack_Pl and
// cEm43GrenadDamageStart_Pl).
inline bool PlayerInEventOf(std::string_view cls, std::string_view playerAction) {
    if (cls.size() < 2 || cls.front() != 'u' || playerAction.size() < cls.size() + 3 || playerAction.front() != 'c') return false;
    if (playerAction.substr(1, cls.size() - 1) != cls.substr(1)) return false;
    const char next = playerAction[cls.size()];
    if (next < 'A' || next > 'Z') return false;
    const std::string_view end = playerAction.substr(playerAction.size() - 3);
    return end == "_PL" || end == "_Pl";
}
// Before a beaten boss's fall is started (DeadBoss::Step's Fall or Refall): a hold that ends in a kill (boss_holds.h
// kLethalHolds, the Uroboros' near grab) is let go first through its escape, at zero health; and an own death
// (kOwnDeathFalls, a fall these classes never had forced online before) waits while a standing player is in the boss's event
// (its grab, the escape from it, U-8's shake): forced from there the player's part could wait for an end that never comes.
// Waiting past kBossFallSeconds, the boss is given up (GaveUp) and held still under the arena's end (online_arena_over.h).
enum class BeforeFall { Start, LetGo, Wait };
inline BeforeFall BeforeFallStep(const ScriptedFall* fall, std::string_view current, bool playerInEvent) {
    if (LethalHold(current) != nullptr) return BeforeFall::LetGo;
    return OwnDeathFall(fall) && playerInEvent ? BeforeFall::Wait : BeforeFall::Start;
}
// The host's boss that counts at its last point, this tick: at it (`hp` <= 1), or its own death asked for and refused.
inline PhaseStep LastPointStep(int hp, bool deathRefused) {
    return hp <= 1 || deathRefused ? PhaseStep::CountDead : PhaseStep::Nothing;
}

}  // namespace rmre5::online_bosses
