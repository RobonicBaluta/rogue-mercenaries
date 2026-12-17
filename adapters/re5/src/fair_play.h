#pragma once

// The Cheaters workshop (2026-12-17, the user's picks): what the game notes of a trainer during a run ("trainer": "the game
// notes their marks in a run (hits that take no health, a magazine that never empties, a gun firing faster than any gun
// can) and the server holds such a run for your look; nothing outside the game is looked at"). Pure code: mod.cpp feeds it
// the player's hits, the gun in hand each tick and the enemies hit; tests/test_fair_play.cpp pins it.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <utility>

namespace rmre5::fairplay {

// The marks' names, as RunController::NoteMark and the run's record carry them.
inline constexpr char kHitNoHealth[] = "hit_no_health";
inline constexpr char kEndlessMagazine[] = "endless_magazine";
inline constexpr char kFastFire[] = "fast_fire";

// A hit the game took no health for: the mod passed it `applied` (> 0), it was no killing blow nor near one (the health
// after it stays above the dying line), no cheat death caught it, and the player's health did not go down.
inline bool HitTookNoHealth(int applied, int hpBefore, int hpAfter, bool rescued, int downAtHp) {
    return applied > 0 && !rescued && hpBefore - applied > downAtHp && hpAfter >= hpBefore;
}

// Hits that took no health before the run is marked: one is a glitch at most, three are a pattern.
inline constexpr int kNoHealthHits = 3;

// The gun in hand, watched each tick and at each of its player's gun hits on an enemy, for an arena.
//  - endless magazine: kEndlessHits gun hits (not melee, no move of the mod's playing) over at least kEndlessSeconds while
//    the gun in hand, which holds rounds and runs out by the run's rules, never had one fewer from one tick to the next;
//  - fast fire: more than kFastRounds rounds out of one gun within one second (no gun of the game nears 40 a second, its
//    fastest at the run's top fire speed about half of it).
inline constexpr int kEndlessHits = 60;
inline constexpr double kEndlessSeconds = 20.0;
inline constexpr int kFastRounds = 40;
// More rounds gone from one tick to the next than any gun fires in one (a reload's hand-back, a move or a stop taking rounds, a
// long hitch): no shots.
inline constexpr int kMostRoundsInATick = 10;

struct Marks {
    bool endless = false;
    bool fast = false;
};

class MagazineWatch {
public:
    void Reset() { *this = MagazineWatch{}; }

    // A tick: the gun in hand's record (its slot; 0 none) and item id (a slot laid out anew holds another gun: no shots), its
    // rounds, and whether it never runs out by the run's rules.
    Marks Tick(double now, std::uintptr_t record, std::uint32_t id, int count, bool infinite) {
        Marks m;
        if (record == 0 || infinite) {
            lastRecord_ = 0;
            return m;
        }
        if (record == lastRecord_ && id == lastId_ && count < lastCount_) {
            guns_[{record, id}].spent = true;
            if (lastCount_ - count <= kMostRoundsInATick) {
                for (int i = 0; i < lastCount_ - count; ++i) shots_.push_back(now);
            }
        }
        lastRecord_ = record;
        lastId_ = id;
        lastCount_ = count;
        while (!shots_.empty() && now - shots_.front() > 1.0) shots_.pop_front();
        if (!fastMarked_ && static_cast<int>(shots_.size()) > kFastRounds) {
            fastMarked_ = true;
            m.fast = true;
        }
        return m;
    }

    // A gun hit on an enemy by this player (not in melee, no move of the mod's playing), with the gun in hand then.
    Marks Hit(double now, std::uintptr_t record, std::uint32_t id, int count, bool infinite) {
        Marks m;
        if (record == 0 || infinite || count <= 0) return m;
        Gun& g = guns_[{record, id}];
        if (g.hits == 0) g.firstHit = now;
        ++g.hits;
        if (!g.spent && !g.marked && g.hits >= kEndlessHits && now - g.firstHit >= kEndlessSeconds) {
            g.marked = true;
            m.endless = true;
        }
        return m;
    }

private:
    struct Gun {
        int hits = 0;
        double firstHit = 0.0;
        bool spent = false;
        bool marked = false;
    };
    std::map<std::pair<std::uintptr_t, std::uint32_t>, Gun> guns_;
    std::uintptr_t lastRecord_ = 0;
    std::uint32_t lastId_ = 0;
    int lastCount_ = 0;
    std::deque<double> shots_;
    bool fastMarked_ = false;
};

}  // namespace rmre5::fairplay
