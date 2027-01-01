#pragma once

#include <cstddef>

#include "rm/economy.h"
#include "rm/rng.h"
#include "rm/routes.h"

namespace rm {

class Content;

/// Looks for a run's maps (EconomyConfig::MapLooks): each node from layer `from` on that is no "?" stop and no boss arena has
/// map_looks.chance of RunMapNode::look, drawn by weight from the looks its map can take; empty otherwise, and everywhere when
/// off. Two draws a node whatever it is, so nothing planned before or after changes another node's: mark the stops first.
/// Nodes before `from` keep theirs (an endless run's map grows from its own start again).
void PlanLooks(const Content& content, Rng& rng, RunMap& map, std::size_t from = 0, bool online = false);

/// The look a node is fought in: nullptr for its map as it is (none planned, a stop's fight, a map the look does not fit).
const EconomyConfig::MapLooks::Look* LookOf(const Content& content, const RunMapNode& node);

}  // namespace rm
