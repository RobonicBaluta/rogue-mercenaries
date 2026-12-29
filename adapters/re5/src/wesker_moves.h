#pragma once

// Midnight Wesker's rework (the user, 2026-11-30: "A and end it early stays", after the design canvas "Wesker Rework"):
// what the adapter decides without the game. His buttons (hold LB: RB, R3, L3 his three moves; while he is Uroboros also
// A, X, B, Y four attacks), a chain of the form's attacks, a press kept for when the move ends, the moves' lengths, and how
// a player looks to the other machine online (his form, the borrowed move he plays, his bursts).
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace rmre5::wesker {

// ---- Buttons -----------------------------------------------------------------------------------------------------------
// A pad button's name as the HUD and the screens show it: the sticks' clicks are L3 and R3 (the settings name them LS, RS).
inline std::string ShownButton(std::string_view name) {
    if (name == "LS") return "L3";
    if (name == "RS") return "R3";
    return std::string(name);
}

// ---- Chains (2026-11-30: "extra attacks well made and refined") --------------------------------------------------------
// An attack started within kChainWindow of the last one's end counts on: the second 15 percent more, the third 30, the
// fourth and on 50. A surge keeps the count as it is (it moves him between attacks); anything later starts at one again.
// The canvas said "of the last one landing"; the lash lands a second in and recovers 0.7 s more, so its end is the mark.
constexpr double kChainWindow = 0.6;
constexpr double kChainShown = 1.5;  // the counter shows this long after the last attack ended
struct Chain {
    int count = 0;
    double endedAt = -100.0;
    bool playing = false;
    // A move of the form starts: the multiplier its hits take.
    double Start(double now, bool surge) {
        if (!playing && now - endedAt > kChainWindow) count = 0;
        if (!surge) count = std::min(count + 1, 99);
        playing = true;
        return Multiplier(std::max(count, 1));
    }
    void Ended(double now) {
        playing = false;
        endedAt = now;
    }
    // The count the HUD shows now (0: none, a single attack is no chain).
    [[nodiscard]] int Shown(double now) const { return count >= 2 && (playing || now - endedAt <= kChainShown) ? count : 0; }
    // A finisher that needs `needed` attacks chained (the arm dance at x3, the Uroboros Wesker Oomph workshop, 2026-12-10,
    // "chain finishers") may go now: the chain that far and still going (an attack playing, or within the window after).
    [[nodiscard]] bool Ready(double now, int needed) const {
        return needed <= 0 || (count >= needed && (playing || now - endedAt <= kChainWindow));
    }
    // What the next attack's chain would be (the HUD's finisher prompt): the count on, or 0 once the window has passed.
    [[nodiscard]] int Live(double now) const { return playing || now - endedAt <= kChainWindow ? count : 0; }
    [[nodiscard]] static double Multiplier(int count) { return count >= 4 ? 1.5 : count == 3 ? 1.3 : count == 2 ? 1.15 : 1.0; }
};

// ---- A press kept for the move's end -----------------------------------------------------------------------------------
// A button pressed while a move plays goes once it ends, when it came within the move's last kKeepWindow; earlier, it is
// not kept (a press too soon is not a queue).
constexpr double kKeepWindow = 0.5;
struct Kept {
    int button = -1;
    double at = 0.0;
    bool Keep(int b, double now, double left) {
        if (b < 0 || left > kKeepWindow) return false;
        button = b;
        at = now;
        return true;
    }
    // The kept button (-1 none), taken.
    int Take() {
        const int b = button;
        button = -1;
        return b;
    }
};

// ---- Lengths -------------------------------------------------------------------------------------------------------------
// A borrowed motion's seconds: its frames at 60 a second over its rate, up to the share where the move cuts it.
constexpr double MotionSeconds(double frames, double rate, double share = 1.0) { return rate > 0.0 ? frames * share / 60.0 / rate : 0.0; }

// ---- How a player looks to the other machine ------------------------------------------------------------------------------
// His form (bits), the borrowed move he plays now (each start counts `serial` on, so the same move twice is two), and his
// bursts so far (each a ring on the floor where he stands).
constexpr std::uint8_t kFormWorn = 1;    // Uroboros's body and arm on him
constexpr std::uint8_t kFormScene = 2;   // his transformation's scene
constexpr std::uint8_t kFormEnding = 4;  // its end (the mass folds in)
constexpr std::uint8_t kFormAll = kFormWorn | kFormScene | kFormEnding;
// The character skills' chains (the Character Skills workshop, 2026-12-10): each character's own melee motions played in a
// row (mod.cpp's SkillChains), for every character, not only Wesker.
enum class Move : std::uint8_t {
    None, Dash, Lunge, Burst, Transform, TransformPlain, Revert, RevertPlain, Strike, Lash, Slam, Javelin, Tornado, Surge, Eruption,
    ArmDance, Leap,  // the Uroboros Wesker Oomph workshop, 2026-12-10
    Haymaker, SweepFlip, CobraChain, MaxStraight, MaxStraightOwn, DiscoSpin,
    SmgSpin, DualSmg, SmgSlide, SmgStream, ArmSweep,  // Battle Suit Jill's Twin Fury and Krauser's Mutated Arm (2026-12-21)
    // Midnight Wesker's own dodge (the boss's four sidesteps) and its answer, the boss's Successive Kick (the Wesker and Uroboros
    // Wesker workshop, 2026-12-28).
    DodgeRight, DodgeLeft, DodgeRightBack, DodgeLeftBack, SuccessiveKick,
};
constexpr std::uint8_t kLastMove = static_cast<std::uint8_t>(Move::SuccessiveKick);
struct Look {
    std::uint8_t form = 0;
    Move move = Move::None;
    std::uint8_t serial = 0;
    std::uint8_t bursts = 0;
    bool operator==(const Look&) const = default;
};
inline bool Valid(const Look& l) { return (l.form & ~kFormAll) == 0 && static_cast<std::uint8_t>(l.move) <= kLastMove; }

// The mod's borrowed moves by name (mod.cpp's BossSteps) and back; Move::None for one that is no Wesker move.
inline const char* BossMoveName(Move m) {
    switch (m) {
        case Move::Dash: return "dash";
        case Move::Lunge: return "lunge";
        case Move::Burst: return "burst";
        case Move::Transform: return "transform";
        case Move::TransformPlain: return "transform_plain";
        case Move::Revert: return "uroboros_revert";
        case Move::RevertPlain: return "uroboros_revert_plain";
        case Move::Strike: return "uroboros_strike";
        case Move::Lash: return "uroboros_lash";
        case Move::Slam: return "uroboros_slam";
        case Move::Javelin: return "uroboros_javelin";
        case Move::Tornado: return "uroboros_tornado";
        case Move::Surge: return "uroboros_surge";
        case Move::Eruption: return "uroboros_eruption";
        case Move::ArmDance: return "uroboros_arm_dance";
        case Move::Leap: return "uroboros_leap";
        case Move::Haymaker: return "haymaker";
        case Move::SweepFlip: return "sweep_flip";
        case Move::CobraChain: return "cobra_chain";
        case Move::MaxStraight: return "max_straight";
        case Move::MaxStraightOwn: return "max_straight_own";
        case Move::DiscoSpin: return "disco_spin";
        case Move::SmgSpin: return "smg_spin";
        case Move::DualSmg: return "dual_smg";
        case Move::SmgSlide: return "smg_slide";
        case Move::SmgStream: return "smg_stream";
        case Move::ArmSweep: return "arm_sweep";
        case Move::DodgeRight: return "dodge_r";
        case Move::DodgeLeft: return "dodge_l";
        case Move::DodgeRightBack: return "dodge_rb";
        case Move::DodgeLeftBack: return "dodge_lb";
        case Move::SuccessiveKick: return "successive_kick";
        case Move::None: break;
    }
    return "";
}
inline Move MoveOf(std::string_view boss) {
    for (std::uint8_t m = 1; m <= kLastMove; ++m) {
        if (boss == BossMoveName(static_cast<Move>(m))) return static_cast<Move>(m);
    }
    return Move::None;
}

// Whose boss's motion list a move's steps without a list of their own are in (preload_players.h kBossSources: that character's
// archive, loaded on both PCs when either player's build borrows from it). The partner's copy plays them from it.
inline const char* BossListOwner(Move m) {
    if (m >= Move::SmgSpin && m <= Move::SmgStream) return "jill";
    if (m == Move::ArmSweep) return "krauser";
    return "wesker";
}

// The other machine's side: what a new look asks of its copy of him.
struct LookChange {
    bool wear = false;    // put Uroboros on the copy
    bool shed = false;    // take it off
    bool play = false;    // start look.move on the copy
    int rings = 0;        // bursts to draw (0 when the first look is only learnt)
};
inline LookChange Compare(const Look* before, const Look& now) {
    LookChange c;
    const bool wasWorn = before != nullptr && (before->form & kFormWorn);
    const bool worn = (now.form & kFormWorn) != 0;
    c.wear = worn && !wasWorn;
    c.shed = !worn && wasWorn;
    c.play = now.move != Move::None && (before == nullptr ? false : (now.serial != before->serial || now.move != before->move));
    if (before != nullptr) c.rings = static_cast<std::uint8_t>(now.bursts - before->bursts);
    if (c.rings > 3) c.rings = 3;  // a burst a second at most: more is a gap in what was heard, drawn as three
    return c;
}

}  // namespace rmre5::wesker
