#pragma once

#include <string>
#include <vector>

// When the track in the Mercenaries theme's place has stopped playing (music.cpp). That place's numbers in the game's
// memory (the track's size, length and loop points, in its lists and its info block) may only change then: changed under
// the playing track, the game's music decoders fault a moment later. That happened twice on 2026-11-22 (0x00455DC0,
// 0x00670500, 0x00454F88: a swap as the match ended), and again on 2026-12-08. That time a style run's last stage ended,
// the run was over, and the theme's own numbers went back under the album song still playing (0x00457870, 0x006705CE,
// 0x00E63F1A, 0.17 s later). Chelas's Discord report "Game Crashes at arena 6 in Style Mode" and the user's run that night
// were both that crash.
//
// The mod treats the match as over once the Mercenaries countdown reaches 0, and the mod sets it to 0 itself to end a match
// (between arenas and at a run's end). The stage, its end screens and its track still go on after that, about 4.5 s, until
// the stage closes (no players on it any more). Some stages open a track of their own at once as the countdown reaches 0:
// the time-up jingle (bgm002), a campaign area's own track (a_bgm013 on stage 100). The track in the theme's place still
// plays then. The game opens each stream three times, and until 2026-12-22 every open counted as another track, so such a
// stage's track alone (three opens, "the second other track") gave way 0.04 s after the match: 21 swaps that early in the
// testers' logs, 5 crashes 0.2 to 0.5 s later (the decoders wrote over the particle buffers and the heap: our buffer lock
// at RogueMercenaries.dll+0x404E1, the game's at 0x0066044C, then 0x006705CE/0x00E63F1A). TarantulaFudge's "Nightmare
// Popokarimu Crashes when loading", Cherri's "Sherry's G-virus", the vote stage soft lock and skinny_adjule's "All dogs go
// to heaven" were all that crash. So a track counts once, and only once the ended match's stage has closed: then the
// first other track (the results screen's or the menus', 2,277 swaps without a crash) gives way. Once the stage has closed,
// 30 s after the match's end gives way too, whatever opened.
//
// While the stage stands, nothing gives way, however long. Until 2026-12-24 the 30 s gave way with the stage still up, and
// the one time it did in all the logs it crashed the game (Discord "not to continue", God-Wesker, 0.4.0, an online guest):
// the trip to the next arena failed, RE5's lobby came up over the arena's stage, the swap came 30.0 s after the match with
// the stage still up, and the decoders faulted 0.24 s later (0x00457870, as on 2026-12-08). A next match that begins first
// keeps the theme as it is (music.cpp says so), which is far better than a crash. The 30 s path also waits until the stage
// has been closed 2 s (the swaps after a close came 0.2 to 0.6 s on, as the next track opened; none at the close itself),
// and a stage with players on it again before any track counted forgets its close (a moment's empty read under RE5's lobby).
namespace rmre5::music {

class Handover {
public:
    static constexpr double kLongest = 30.0;  // s after the match's end: given way whatever opened, once its stage has closed
    static constexpr double kSettle = 2.0;    // s the stage stays closed before kLongest gives way with no track since

    // What OtherTrackOpened made of an open.
    enum class Open {
        Ignored,      // no match over, or that track already seen (the game opens each stream three times)
        Counted,      // another track after the stage closed: the theme's place gave way
        StageStands,  // the first open of a track while the ended match's stage still stands: not counted
    };

    // A match began: its track plays in the theme's place (or the theme itself does).
    void MatchBegan() {
        state_ = State::Match;
        Clear();
    }
    // The match is over (the countdown at 0): its track may play on while its stage stands (stageUp: players on it).
    void MatchEnded(double now, bool stageUp) {
        state_ = State::After;
        overAt_ = now;
        Clear();
        if (!stageUp) goneAt_ = now;
    }
    // Each tick, before the tick's opens: whether players stand on the stage. True the moment the ended match's stage is
    // seen closed. Players on it again before any track counted: that close is forgotten (Reopened counts it).
    bool StageSeen(bool up, double now) {
        if (state_ != State::After) return false;
        if (up) {
            if (goneAt_ >= 0.0 && counted_.empty()) {
                goneAt_ = -1.0;
                ++reopened_;
            }
            return false;
        }
        if (goneAt_ >= 0.0) return false;
        goneAt_ = now;
        return true;
    }
    // The game opened a track of its lists other than the one in the theme's place, no match on.
    Open OtherTrackOpened(const std::string& track) {
        if (state_ != State::After) return Open::Ignored;
        std::vector<std::string>& seen = goneAt_ < 0.0 ? held_ : counted_;
        for (const std::string& t : seen) {
            if (t == track) return Open::Ignored;
        }
        seen.push_back(track);
        return goneAt_ < 0.0 ? Open::StageStands : Open::Counted;
    }
    // Whether no track plays in the theme's place now: the place may change.
    bool GivenWay(double now) const {
        switch (state_) {
            case State::Quiet: return true;  // no match since the game started
            case State::Match: return false;
            case State::After: break;
        }
        return goneAt_ >= 0.0 && (!counted_.empty() || (now - overAt_ >= kLongest && now - goneAt_ >= kSettle));
    }
    bool MatchOn() const { return state_ == State::Match; }
    // Since the last match's end (for the log).
    int Others() const { return static_cast<int>(counted_.size()); }
    int HeldBack() const { return static_cast<int>(held_.size()); }  // tracks opened while its stage stood
    int Reopened() const { return reopened_; }  // closes forgotten since the match's end (players on the stage again)
    std::string FirstOther() const { return counted_.empty() ? std::string() : counted_.front(); }  // the one that gave way
    bool StageGone() const { return state_ == State::After && goneAt_ >= 0.0; }
    double SinceEnd(double now) const { return state_ == State::After ? now - overAt_ : 0.0; }
    double StageGoneAfter() const { return StageGone() ? goneAt_ - overAt_ : -1.0; }  // s from the match's end

private:
    enum class State { Quiet, Match, After };
    void Clear() {
        goneAt_ = -1.0;
        reopened_ = 0;
        counted_.clear();
        held_.clear();
    }
    State state_ = State::Quiet;
    double overAt_ = -1.0;
    double goneAt_ = -1.0;   // when the ended match's stage was seen closed
    int reopened_ = 0;
    std::vector<std::string> counted_;
    std::vector<std::string> held_;
};

}  // namespace rmre5::music
