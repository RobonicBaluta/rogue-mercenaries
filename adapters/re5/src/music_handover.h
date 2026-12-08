#pragma once

// When the track in the Mercenaries theme's place has stopped playing (music.cpp). That place's numbers in the game's
// memory (the track's size, length and loop points, in its lists and its info block) may only change then: changed under
// the playing track, the game's music decoders fault a moment later. That happened twice on 2026-11-22 (0x00455DC0,
// 0x00670500, 0x00454F88: a swap as the match ended), and again on 2026-12-08. That time a style run's last stage ended,
// the run was over, and the theme's own numbers went back under the album song still playing (0x00457870, 0x006705CE,
// 0x00E63F1A, 0.17 s later). Chelas's Discord report "Game Crashes at arena 6 in Style Mode" and the user's run that night
// were both that crash.
//
// The mod treats the match as over once the Mercenaries countdown reaches 0, and the mod sets it to 0 itself to end a match
// (between arenas and at a run's end). The stage, its end screens and its track still go on after that. The track has
// stopped 1 s after the game opens the first other track of its lists (the results screen's, about 5 s on, or the stage
// screen's), or at the second, or 30 s after the match's end if none opens.
namespace rmre5::music {

class Handover {
public:
    // A match began: its track plays in the theme's place (or the theme itself does).
    void MatchBegan() {
        state_ = State::Match;
        others_ = 0;
        otherAt_ = -1.0;
    }
    // The match is over (the countdown at 0): its track may play on.
    void MatchEnded(double now) {
        state_ = State::After;
        overAt_ = now;
        others_ = 0;
        otherAt_ = -1.0;
    }
    // The game opened a track of its lists other than the one in the theme's place, no match on.
    void OtherTrackOpened(double now) {
        if (state_ != State::After) return;
        if (others_++ == 0) otherAt_ = now;
    }
    // Whether no track plays in the theme's place now: the place may change.
    bool GivenWay(double now) const {
        switch (state_) {
            case State::Quiet: return true;  // no match since the game started
            case State::Match: return false;
            case State::After: break;
        }
        return others_ >= 2 || (otherAt_ >= 0.0 && now - otherAt_ >= 1.0) || now - overAt_ >= 30.0;
    }
    bool MatchOn() const { return state_ == State::Match; }
    // Since the last match's end (for the log).
    int Others() const { return others_; }
    double SinceEnd(double now) const { return state_ == State::After ? now - overAt_ : 0.0; }

private:
    enum class State { Quiet, Match, After };
    State state_ = State::Quiet;
    double overAt_ = -1.0;
    int others_ = 0;
    double otherAt_ = -1.0;
};

}  // namespace rmre5::music
