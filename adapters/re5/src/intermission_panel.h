#pragma once

namespace rmre5::matchui {

struct View;
/// Split screen's vote on one map: the map across the screen, each player's half under it (either view may be null: that
/// player has voted and waits, or is not on the vote).
void DrawSplitRoute(const View* first, const View* second);
void DrawIntermissionPanel(const View& view, int seat);

}  // namespace rmre5::matchui
