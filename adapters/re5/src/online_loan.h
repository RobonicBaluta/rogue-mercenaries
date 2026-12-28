#pragma once

// Irving's Loan online (2026-12-28, Online: the next batch, R): the intermission view's LoanBlock as this PC says it. The host's run
// owes it (rm::RunController::LoanEach: each player gets the whole Naira and owes it whole, each at their own shop); the view
// carries the stop and choice it was taken at and the numbers, and each PC names the lender and says its lines from its own
// stops.json (the choice's online version: the same file on both PCs). Plain data, no engine.

#include <optional>
#include <string>

#include "online_intermission_messages.h"
#include "rm/content.h"
#include "rm/stops.h"

namespace rmre5::online_loan {

// The loan as this PC's content has it: the lender and its lines from the stop's choice as online plays it (rm::OnlineVersion),
// what this player owes and when from the block. None without a loan, or for a stop or choice this PC's content does not have.
inline std::optional<rm::StopLoan> LoanOf(const rm::Content& content, const online_intermission::LoanBlock& block) {
    const auto& stops = content.stops().stops;
    if (!block.Any() || block.stop > stops.size() || block.choice == 0) return std::nullopt;
    const rm::StopDef online = rm::OnlineVersion(stops[block.stop - 1u]);
    if (block.choice > online.choices.size()) return std::nullopt;
    const rm::StopChoice& choice = online.choices[block.choice - 1u];
    rm::StopLoan loan = choice.win.loan.Any() ? choice.win.loan : choice.lose.loan;
    if (!loan.Any()) return std::nullopt;
    loan.due = block.due;
    loan.arenas = block.arenas;
    return loan;
}

// The run map's top line and the shop's, as solo's (rm::LoanLine): what is owed and when ("Irving wants N15,000 each in 3
// arenas"), or the men still to come. Empty when nothing is owed and no one comes.
inline std::string Line(const rm::Content& content, const online_intermission::LoanBlock& block) {
    const auto loan = LoanOf(content, block);
    return loan ? rm::LoanLine(*loan, block.collectors, (block.flags & online_intermission::kLoanEach) != 0) : std::string();
}

}  // namespace rmre5::online_loan
