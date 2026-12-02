#pragma once

// The online leaderboards' HTTPS calls (rm/leaderboard.h; the plan's step 3): one thread of their own, so the game never
// waits on the network. Windows' own HTTPS client (winhttp.dll, which Proton provides too), loaded when the first call
// is made, never at the game's start. The game thread hands over calls and takes the answers back each tick.

#include <string>
#include <vector>

namespace rmre5::boardnet {

struct Answer {
    int id = 0;
    int status = 0;      // the HTTP status; 0: no answer (no connection, a timeout, no winhttp.dll)
    std::string body;    // the answer's text (at most 256 KB)
    std::string error;   // why there is no answer ("" when there is one)
    double seconds = 0;  // how long it took
};

/// Queues a POST of `body` (JSON) to https://<host><path> with the publishable key; returns its id (> 0).
int Post(const std::string& path, const std::string& body);
/// The answers that arrived since the last call, in the order they came.
std::vector<Answer> TakeAnswers();
/// Calls queued or under way.
int Pending();

}  // namespace rmre5::boardnet
