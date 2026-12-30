#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "rm/run_state.h"

namespace rm {

// The vote preview and DebitTeam must agree, including the odd coin and any short wallets.
// Call only for an affordable cost paid from individual wallets.
inline std::vector<std::int64_t> TeamCostShares(const RunState& run, int seats, std::int64_t amount, bool stop = true) {
    if (seats < 2 || !run.own_wallets || amount <= 0) return {};
    std::vector<std::int64_t> share(static_cast<std::size_t>(seats));
    // Vote order cannot change a quoted stop price. Pairs and loan repayments keep their original split.
    const int remainderSeat = stop && seats > 2 ? 0 : run.active_seat;
    std::int64_t rest = amount;
    for (int seat = 0; seat < seats; ++seat) {
        auto& pays = share[static_cast<std::size_t>(seat)];
        pays = std::min(amount / seats + (seat == remainderSeat ? amount % seats : 0), PurseOf(run, seat).balance);
        rest -= pays;
    }
    for (int seat = 0; seat < seats && rest > 0; ++seat) {
        auto& pays = share[static_cast<std::size_t>(seat)];
        const std::int64_t more = std::min(rest, PurseOf(run, seat).balance - pays);
        pays += more;
        rest -= more;
    }
    return share;
}

}  // namespace rm
