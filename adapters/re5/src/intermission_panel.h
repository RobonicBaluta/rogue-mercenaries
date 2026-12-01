#pragma once

#include <cstdint>

namespace rmre5::matchui {

struct View;
/// Split screen's vote on one map: the map across the screen, each player's half under it (either view may be null: that
/// player has voted and waits, or is not on the vote).
void DrawSplitRoute(const View* first, const View* second);
void DrawIntermissionPanel(const View& view, int seat);
/// The stage's end or a box reel (2026-12-01) is playing on `seat`'s screen now (`id`: nativemenu::StageClear's or
/// Roulette's). A press then ends it (EndAnimation) rather than going on; the next press goes on.
bool AnimationPlaying(int seat, std::uint32_t id);
void EndAnimation(int seat, std::uint32_t id);

}  // namespace rmre5::matchui
