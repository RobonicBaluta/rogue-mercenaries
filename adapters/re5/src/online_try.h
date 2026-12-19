#pragma once

// An online try that reaches no arena, for the test builds' logs (the user's ask on the desk's "online" card, 2026-12-19:
// "make so people that are on the beta when they play online get us logs and information if they don't already so we can
// continue working on the online aspect").
//
// What the testers' uploads showed (12-12 to 12-19): no online session's logs since 0.3.7f, while crashes kept coming. A
// session's logs went only once an arena was played (send_logs.h WorthSending), and every online try in the testers' own
// logs ended before one: a host's partner without the mod refused after 6 s (12-18), Browse with 0 hosts listed (12-18,
// 12-19). So the online flow now notes each step in a few words (the lobby's code calls Note, from whichever thread it runs
// on), and send_logs_drive.inc watches each try from the online flow's start until it has been off 10 s: its steps go as
// a "session" upload with 0 arenas (the service takes it as it is), in `ended` and in summary.txt; a session that sends its
// own upload takes the steps before it into its summary.txt. Pure code but the store's lock: tests/test_send_logs.cpp.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace rmre5::onlinetry {

/// The online flow's steps in short words, in order; the same step twice running is counted, not repeated.
class Notes {
public:
    static constexpr std::size_t kKeep = 40;  // steps kept: the first 10 (what started it) and the last 30 (how it ended)
    static constexpr std::size_t kFirst = 10;

    void Add(std::string step) {
        if (step.empty()) return;
        ++revision_;
        if (!steps_.empty() && steps_.back().text == step) {
            ++steps_.back().count;
            return;
        }
        if (steps_.size() >= kKeep) {
            steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(kFirst));
            ++dropped_;
        }
        steps_.push_back({std::move(step), 1});
    }
    bool empty() const { return steps_.empty(); }
    std::size_t size() const { return steps_.size(); }
    std::uint32_t revision() const { return revision_; }

    /// One line (the upload's `ended`: the service keeps 160 characters): the steps joined by "; ". Too long, the first
    /// steps that fit, " ... ", and the last one (how it ended); whole steps only.
    std::string Line(std::size_t max) const {
        std::vector<std::string> parts;
        for (std::size_t i = 0; i < steps_.size(); ++i) {
            if (dropped_ > 0 && i == kFirst) parts.push_back("(" + std::to_string(dropped_) + " more)");
            parts.push_back(Text(steps_[i]));
        }
        std::string all;
        for (const std::string& p : parts) all += (all.empty() ? "" : "; ") + p;
        if (all.size() <= max) return all;
        const std::string tail = " ... " + parts.back();
        if (tail.size() >= max) return parts.back().substr(0, max);
        std::string head;
        for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
            const std::string next = head.empty() ? parts[i] : head + "; " + parts[i];
            if (next.size() + tail.size() > max) break;
            head = next;
        }
        return head.empty() ? parts.back().substr(0, max) : head + tail;
    }

    /// summary.txt's lines: one step each, indented.
    std::string List() const {
        std::string out;
        for (std::size_t i = 0; i < steps_.size(); ++i) {
            if (dropped_ > 0 && i == kFirst) out += "  (" + std::to_string(dropped_) + " more steps left out)\n";
            out += "  " + Text(steps_[i]) + "\n";
        }
        return out;
    }

private:
    struct Step {
        std::string text;
        int count = 1;
    };
    static std::string Text(const Step& s) { return s.count > 1 ? s.text + " (x" + std::to_string(s.count) + ")" : s.text; }

    std::vector<Step> steps_;
    std::size_t dropped_ = 0;
    std::uint32_t revision_ = 0;
};

/// What the game thread sees each tick (send_logs_drive.inc).
struct Tick {
    double now = 0.0;      // seconds
    bool online = false;   // the online flow on: ONLINE CO-OP's row taken, RE5's lobby, a map travel, a match
    bool session = false;  // an online session (send_logs.h SessionWatch) is on: the try goes on until it ends
    bool noted = false;    // steps wait in the notes (a step can come with the flow already off: "PUBLIC SEARCH UNAVAILABLE")
    std::uint32_t revision = 0;  // the notes' (Revision): a new step keeps the try going
    const char* role = "";  // "host" or "guest" as ONLINE CO-OP's row says, "" not known
    std::uint64_t lobby = 0;
    std::string partner;
};

/// One try, from the online flow's start until the flow has been off kQuiet seconds.
struct Try {
    std::string role;  // "host" once it hosted, else "guest" or ""
    std::uint64_t lobby = 0;  // the last Steam lobby read (the desk pairs the two sides by it)
    std::uint64_t epoch = 0;  // a match's arena epoch, when one loaded and sent nothing of its own (pairs them with no lobby)
    std::string partner;      // the last partner's Steam name read
    bool afterSession = false;  // a session in it sent its own upload: the steps now are the ones after it
};

class Watch {
public:
    enum class Step { None, Started, Ended };
    /// The online flow off this long, with no new step, ends a try. Leaving a search for HOST PUBLIC (Browse's empty
    /// list) or pressing an unavailable row again stays one try; a step noted with the flow off ends 10 s later.
    static constexpr double kQuiet = 10.0;

    Step Observe(const Tick& t) {
        if (!active_) {
            if (!t.online && !t.noted) return Step::None;
            active_ = true;
            try_ = Try{};
            revision_ = t.revision;
            offSince_ = t.online ? -1.0 : t.now;
            Note(t);
            return Step::Started;
        }
        Note(t);
        if (t.online || t.session) {
            offSince_ = -1.0;
            revision_ = t.revision;
            return Step::None;
        }
        if (offSince_ < 0.0 || t.revision != revision_) offSince_ = t.now;
        revision_ = t.revision;
        if (t.now - offSince_ < kQuiet) return Step::None;
        active_ = false;
        return Step::Ended;
    }
    bool active() const { return active_; }
    const Try& current() const { return try_; }
    /// A session in it sent its own upload with the steps so far (send_logs_drive.inc took them): what follows is new.
    void SessionSent() { try_.afterSession = true; }
    /// A session in it ended with nothing of its own sent: its lobby or arena epoch pairs this try with the partner's.
    void SessionUnsent(std::uint64_t lobby, std::uint64_t epoch) {
        if (lobby != 0 && try_.lobby == 0) try_.lobby = lobby;
        if (epoch != 0 && try_.epoch == 0) try_.epoch = epoch;
    }

private:
    void Note(const Tick& t) {
        const std::string role = t.role ? t.role : "";
        if (role == "host" || (try_.role.empty() && !role.empty())) try_.role = role;
        if (t.lobby != 0) try_.lobby = t.lobby;
        if (!t.partner.empty()) try_.partner = t.partner;
    }

    bool active_ = false;
    double offSince_ = -1.0;
    std::uint32_t revision_ = 0;
    Try try_;
};

/// The upload's `lobby`, what the desk pairs the two sides by: the Steam lobby, else a loaded match's arena epoch.
inline std::string PairKey(const Try& t) {
    return t.lobby ? std::to_string(t.lobby) : t.epoch ? std::to_string(t.epoch) : std::string();
}
/// The upload's `ended` for a try (160 characters at the service).
inline std::string Ended(const Notes& notes) { return "no arena: " + notes.Line(150); }
/// The same kept in the session file: shorter, as a closed game adds "; the game closed before its logs went".
inline std::string EndedKept(const Notes& notes) { return "no arena: " + notes.Line(100); }

inline constexpr int kMaxPerStart = 3;  // tries sent a start (the service takes 20 uploads a day from one install)

/// Which ended tries go, a start's: one with steps, at most kMaxPerStart, never the same steps as the last one sent (the
/// same unavailable row pressed again and again).
class Gate {
public:
    /// "" when it goes (counted), else why not.
    std::string Take(const Notes& notes) {
        if (notes.empty()) return "nothing noted";
        const std::string ended = Ended(notes);
        if (ended == last_) return "the same steps as the last try sent";
        if (sent_ >= kMaxPerStart) return std::to_string(sent_) + " tries sent this start already";
        ++sent_;
        last_ = ended;
        return {};
    }
    int sent() const { return sent_; }

private:
    int sent_ = 0;
    std::string last_;
};

// ---- the store the lobby's code notes into (any thread) -------------------------------------------------------------------
namespace detail {
inline std::mutex& Lock() {
    static std::mutex m;
    return m;
}
inline Notes& Store() {
    static Notes n;
    return n;
}
inline std::atomic<bool>& On() {
    static std::atomic<bool> on{false};
    return on;
}
}  // namespace detail

/// Notes are kept only once a test build's sending started (Enable); a public build notes nothing.
inline void Enable() { detail::On().store(true); }
inline void Note(std::string step) {
    if (!detail::On().load()) return;
    std::lock_guard lock(detail::Lock());
    detail::Store().Add(std::move(step));
}
inline Notes Take() {
    std::lock_guard lock(detail::Lock());
    return std::exchange(detail::Store(), Notes{});
}
inline Notes Peek() {
    std::lock_guard lock(detail::Lock());
    return detail::Store();
}
inline bool Waiting() {
    std::lock_guard lock(detail::Lock());
    return !detail::Store().empty();
}
/// Changes with each step noted (0: none since the last Take).
inline std::uint32_t Revision() {
    std::lock_guard lock(detail::Lock());
    return detail::Store().revision();
}

}  // namespace rmre5::onlinetry
