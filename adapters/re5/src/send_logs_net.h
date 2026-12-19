#pragma once

// Test builds' logs on a thread of their own (send_logs.h; the user's picks in the Online: What's Next workshop, 2026-12-09,
// T2 "upload" and T3 "auto"): the ZIP is packed into an outbox under the data folder and sent from there, so the game never
// waits on the disk or the network. Windows' own HTTPS client (winhttp.dll, loaded as leaderboard_net.cpp loads it) once
// the first upload goes. The game thread queues the work and takes back what came of it each tick (send_logs_drive.inc).

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "send_logs.h"

namespace rmre5::sendlogs {

struct PackRequest {
    Meta meta;  // its kind, role, partner, lobby, ended, arenas, install, Steam name, version, time (its DLL hash: filled here)
    std::filesystem::path logDir;     // logs/: *.log, *.jsonl, *.txt (as MAKE A BUG REPORT packs them)
    std::filesystem::path configDir;  // configs/: *.json
    std::vector<std::filesystem::path> extra;  // extra/: the run's save, the menu settings, adapter.json
    std::vector<std::string> users;   // the Windows user names to take out of the paths
    std::vector<std::string> secrets;  // never sent: overwritten in a crash dump (the leaderboards' secret)
    std::string summary;              // summary.txt's first lines
    // The start's check (T3: a crash's logs, or a session the game closed on, at the next start): the previous start's log
    // decides; `session` is the one the game closed on (its marker), if any. Nothing to send: an Event of What::Nothing.
    bool startCheck = false;
    std::filesystem::path previousLog;
    std::optional<Session> session;
    // A public build's online upload (P1): logs/adapter.log alone, its lines from `logFrom` to `logTo` (local time,
    // "YYYY-MM-DD HH:MM:SS"; CutLogWindow); no other log, no crash dump.
    bool onlineOnly = false;
    std::string logFrom, logTo;
};

struct Event {
    enum class What {
        Nothing,     // a start's check found nothing to send
        Packed,      // an entry is in the outbox (`entry`, `bytes`; `why`: what the 10 MB cap cut)
        PackFailed,  // `why`
        Sent,        // `code`
        Dropped,     // a 400 or 413: gone for good (`why`)
        NotToday,    // a 429: nothing more today
        Failed,      // kept to try again (`why`)
        Paused,      // the player left the menus mid-upload: it goes again from the menus
        Cleared,     // SEND LOGS turned OFF: the automatic entries waiting are gone (`bytes`: how many)
    };
    What what = What::Nothing;
    std::string kind;
    std::string entry;
    std::string code;
    std::string why;
    std::uint64_t bytes = 0;
    double seconds = 0;
};

/// Once: the outbox folder and the DLL whose hash goes in the meta.
void Configure(const std::filesystem::path& outbox, const std::filesystem::path& dll);
/// Packs an entry into the outbox (the oldest goes past five).
void Pack(PackRequest request);
/// Sends what the outbox holds, oldest first: the automatic entries only with `automatic` (SEND LOGS on AUTO, after the
/// first time's card); `tests` (the TESTS marks) go in each one's meta. Stops at a failure, a 429 or the menus' end.
void Upload(bool automatic, nlohmann::json tests);
/// SEND LOGS turned OFF: the automatic entries still waiting are deleted.
void DropAutomatic();
/// The game thread, each tick: at the menus (no fight). An upload under way stops between its pieces when this goes false.
void SetMayUpload(bool menus);
std::vector<Event> TakeEvents();
/// Jobs queued or under way.
int Pending();

}  // namespace rmre5::sendlogs
