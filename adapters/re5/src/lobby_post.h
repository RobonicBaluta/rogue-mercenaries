#pragma once
// Public Rogue lobbies on the leaderboards' server (desk online-2, the Online: The Next Things workshop, 2026-12-19, F1 "post":
// "a hosts count on ONLINE CO-OP and Quick Join that hosts when nobody is, plus the Discord post per public lobby through the
// server and the bot (L1)"). The game's public host says its lobby is up (server/supabase/functions/lobbies "up", every 60 s
// and at once on a change) and gone when it ends ("down"); ONLINE CO-OP asks how many are up ("count") for its rows. The game
// never talks to Discord: the bot reads the lobbies their hosts let it post. A player's first public online play asks first
// (L1: "A player's first public host asks before their name is posted"); until then a lobby only counts, unnamed and unposted.
// Pure: the calls' bodies and when to make them; mod.cpp sends them through boardnet.
//
// Better join (desk better-join, the Better join workshop 2026-12-24, https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD): the
// host's LB POST ON DISCORD on its lobby's empty seat posts the lobby whatever DISCORD LOBBIES says (`pressed`; FRIENDS ONLY
// too, `listed` false keeps it out of the counts) and asks the bot to move its card to the newest (`push`, at once, at most
// every kPushEvery seconds: the server says when again). A posted lobby carries the host's Steam id for its JOIN link.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace rmre5::lobbypost {

inline constexpr char kPath[] = "/functions/v1/lobbies";
inline constexpr double kUpEvery = 60.0;       // the server forgets a lobby unseen 150 s
inline constexpr double kChangeAfter = 5.0;    // a change goes at once, at most this often
inline constexpr double kCountEvery = 30.0;    // ONLINE CO-OP asks again this often while it shows
inline constexpr double kCountShown = 90.0;    // a count this old is no longer shown
inline constexpr double kAnswerWait = 45.0;    // a call with no answer this long is given up
inline constexpr double kRefusedFor = 300.0;   // a lobby the server refused is tried again after this long
inline constexpr double kPushEvery = 120.0;    // LB POST ON DISCORD again after this long (the server's PUSH_EVERY)

// MOD SETTINGS' DISCORD LOBBIES (menu_settings.json "discord_lobbies").
enum class Consent { Ask, Name, Anon, Off };
inline Consent ConsentOf(std::string_view key) {
    if (key == "name") return Consent::Name;
    if (key == "anon") return Consent::Anon;
    if (key == "off") return Consent::Off;
    return Consent::Ask;
}
inline const char* Key(Consent c) {
    switch (c) {
        case Consent::Name: return "name";
        case Consent::Anon: return "anon";
        case Consent::Off: return "off";
        case Consent::Ask: break;
    }
    return "ask";
}
inline const char* Label(Consent c) {
    switch (c) {
        case Consent::Name: return "WITH MY NAME";
        case Consent::Anon: return "WITHOUT MY NAME";
        case Consent::Off: return "OFF";
        case Consent::Ask: break;
    }
    return "ASK ME";
}

enum class State { Open, Full, Playing };
inline const char* Key(State s) { return s == State::Playing ? "playing" : s == State::Full ? "full" : "open"; }

// What a public host's lobby is now.
struct Lobby {
    std::uint64_t id = 0;   // the Steam lobby
    std::string build;      // LobbyCompatibilityTag: the same one plays together
    std::string version;    // the mod's ("0.3.9h")
    bool test = false;      // a test build
    State state = State::Open;
    int arena = 0;          // the arena under way while playing
    int stage = -1;         // the starting arena's map (-1 unknown)
    int arenas = 0;         // the run's length (0 endless)
    int ascension = 0;
    std::string wear;       // the host's "character/skin"
    Consent consent = Consent::Ask;
    std::string name;       // the host's Steam name (sent only with Consent::Name)
    bool listed = true;     // false: FRIENDS ONLY (out of every search, never counted; posted only by LB)
    bool pressed = false;   // the host pressed LB POST ON DISCORD for this lobby: posted whatever DISCORD LOBBIES says
    std::string host;       // the host's Steam id in decimal (sent only with a post: the card's JOIN link)
    std::string bingo;      // Project Bingo online (2026-12-25, the user's "browse"): the host's version when its run may have
                            // Bingo's enemies online ("V3", online_bingo::BrowseTag's), "" none: the card's PROJECT BINGO tag
    int members = 0, capacity = 0;  // zero until the roster is known
    bool operator==(const Lobby&) const = default;
};

// Whether the bot may post it: DISCORD LOBBIES' yes, or LB pressed for it (then without the name unless WITH MY NAME).
inline bool Posted(const Lobby& l) { return l.pressed || l.consent == Consent::Name || l.consent == Consent::Anon; }

// The JOIN link the bot's card carries, and the host's clipboard gets with LB: the lobbies function's GET, 302 to Steam's join.
inline std::string JoinLink(std::string_view host, std::uint64_t lobby) {
    return "https://" + std::string(host) + kPath + "?join=" + std::to_string(lobby);
}

// A fresh token for a lobby (128 bits, hex): the server keeps only its SHA-256, and only its holder changes or ends the lobby.
inline std::string NewToken() {
    std::random_device rd;
    static constexpr char hex[] = "0123456789abcdef";
    std::string t;
    for (int i = 0; i < 4; ++i) {
        const std::uint32_t v = rd();
        for (int b = 0; b < 8; ++b) t.push_back(hex[(v >> (b * 4)) & 15]);
    }
    return t;
}

// A Steam person's id as the server takes it (17 digits, an individual account's top half 0x01100001).
inline bool PersonId(std::string_view id) {
    if (id.size() != 17 || id.find_first_not_of("0123456789") != std::string_view::npos) return false;
    std::uint64_t v = 0;
    for (const char c : id) v = v * 10 + static_cast<std::uint64_t>(c - '0');
    return (v >> 32) == 0x01100001ull;
}

inline std::string UpBody(const Lobby& l, const std::string& token, bool push = false) {
    const bool post = Posted(l);
    nlohmann::json j = {
        {"action", "up"}, {"lobby", std::to_string(l.id)}, {"token", token}, {"build", l.build}, {"version", l.version},
        {"test", l.test}, {"state", Key(l.state)}, {"arena", l.arena}, {"arenas", l.arenas}, {"ascension", l.ascension},
        {"wear", l.wear}, {"post", post}, {"listed", l.listed},
    };
    if (l.stage >= 0) j["stage"] = l.stage;
    if (l.capacity >= 2 && l.capacity <= 4 && l.members >= 1 && l.members <= l.capacity) {
        j["members"] = l.members;
        j["capacity"] = l.capacity;
    }
    if (l.consent == Consent::Name && !l.name.empty()) j["name"] = l.name;  // the name only with the host's OK to post it
    if (post && PersonId(l.host)) j["host"] = l.host;  // the JOIN link's, only with a post
    if (push && post && PersonId(l.host)) j["push"] = true;
    if (!l.bingo.empty()) j["bingo"] = l.bingo;
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// An "up" answer's push (LB POST ON DISCORD): whether the bot moves the card now, whether it pings, and in how many seconds LB
// posts again.
struct PushAnswer {
    bool pushed = false;
    bool ping = false;
    int again = 0;
};
inline std::optional<PushAnswer> ParsePush(const std::string& body) {
    const auto j = nlohmann::json::parse(body, nullptr, false);
    if (!j.is_object() || !j.value("ok", false)) return std::nullopt;
    const auto it = j.find("push");
    if (it == j.end() || !it->is_object()) return std::nullopt;
    PushAnswer a;
    a.pushed = it->value("pushed", false);
    a.ping = a.pushed && it->value("ping", false);
    const auto again = it->find("again");
    if (again != it->end() && again->is_number_integer()) a.again = static_cast<int>(std::clamp<long long>(again->get<long long>(), 0, 3600));
    return a;
}
inline std::string DownBody(std::uint64_t lobby, const std::string& token) {
    return nlohmann::json{{"action", "down"}, {"lobby", std::to_string(lobby)}, {"token", token}}.dump();
}
inline std::string CountBody(const std::string& build) { return nlohmann::json{{"action", "count"}, {"build", build}}.dump(); }

struct Counts {
    int hosts = 0;     // lobbies with an open seat, any version
    int joinable = 0;  // of them, this build's
    int playing = 0;   // runs under way
};
inline std::optional<Counts> ParseCounts(const std::string& body) {
    const auto j = nlohmann::json::parse(body, nullptr, false);
    if (!j.is_object() || !j.value("ok", false)) return std::nullopt;
    const auto n = [&j](const char* k) -> std::optional<int> {
        const auto it = j.find(k);
        if (it == j.end() || !it->is_number_integer()) return std::nullopt;
        const auto v = it->get<long long>();
        return v >= 0 && v <= 100000 ? std::optional<int>(static_cast<int>(v)) : std::nullopt;
    };
    const auto hosts = n("hosts"), joinable = n("joinable"), playing = n("playing");
    if (!hosts || !joinable) return std::nullopt;
    return Counts{*hosts, std::min(*joinable, *hosts), playing.value_or(0)};
}

// The host's side: which call to make now for the lobby it keeps up (none: no public lobby hosted).
class Poster {
public:
    enum class Kind { Up, Down };
    struct Call {
        Kind kind = Kind::Up;
        std::string body;
        std::uint64_t lobby = 0;
        bool push = false;  // LB POST ON DISCORD's
    };
    // The empty seat's LB line: when the lobby was last posted (pushed) and when LB posts it again (now's clock; -1 never).
    struct PushView {
        double postedAt = -1.0;
        double againAt = -1.0;
        bool sending = false;  // pressed, its answer not back yet
        bool failed = false;   // the last press was not taken (no answer, or the server said no)
        bool pinged = false;   // the last post pinged the Co-op ping role
    };

    std::optional<Call> Tick(double now, const std::optional<Lobby>& current) {
        if (inFlight_) {
            if (now - sentAt_ < kAnswerWait) return std::nullopt;
            inFlight_ = false;  // no answer: the next call goes
            if (inFlightPush_ && push_.sending) {
                push_.sending = false;  // LB's post got no answer: LB again
                push_.failed = true;
            }
        }
        // A lobby ended, or another one began: the old one goes first.
        if (sent_ && (!current || current->id != sent_->id)) {
            Call call{Kind::Down, DownBody(sent_->id, token_), sent_->id};
            if (pushLobby_ == sent_->id) {  // the old lobby's LB times go with it (a press for a new one stays)
                push_ = PushView{};
                pushWanted_ = false;
            }
            sent_.reset();
            refused_ = 0;
            return Begin(now, std::move(call));
        }
        if (!current || current->id == 0) {
            DropPush();
            return std::nullopt;
        }
        if (pushLobby_ != current->id) {  // another lobby: its own LB times
            pushLobby_ = current->id;
            push_ = PushView{};
            pushWanted_ = false;
        }
        if (current->id == refused_ && now - refusedAt_ < kRefusedFor) {
            DropPush();
            return std::nullopt;
        }
        // One token a lobby: the same lobby back after its down (a down the server never got) is still this game's.
        if (!sent_ && current->id != tokenLobby_) {
            token_ = NewToken();
            tokenLobby_ = current->id;
        }
        const bool changed = !sent_ || !(*sent_ == *current);
        // LB's push goes at once (a posted lobby with the host's id only); a new lobby too; a change at most every 5 s; the
        // same every 60 s.
        const bool push = pushWanted_ && Posted(*current) && PersonId(current->host);
        if (!push) DropPush();
        // An open room beginning its countdown must lose JOIN even just after a membership update.
        const bool closed = sent_ && sent_->state == State::Open && current->state != State::Open;
        if (!push && !closed && sent_ && !(changed && now - sentAt_ >= kChangeAfter) && now - sentAt_ < kUpEvery) return std::nullopt;
        pushWanted_ = false;
        sent_ = current;
        return Begin(now, Call{Kind::Up, UpBody(*current, token_, push), current->id, push});
    }

    // LB POST ON DISCORD for the lobby `lobby` (the one Tick is given): its next up pushes. False while the last push's wait
    // is not over (kPushEvery, or what the server said) or one is on its way.
    bool Push(double now, std::uint64_t lobby) {
        if (lobby == 0) return false;
        if (pushLobby_ != lobby) {
            pushLobby_ = lobby;
            push_ = PushView{};
        }
        if (push_.sending || pushWanted_ || (push_.againAt >= 0.0 && now < push_.againAt)) return false;
        pushWanted_ = true;
        push_.sending = true;
        push_.failed = false;
        return true;
    }
    // The LB line's times for `lobby` (an empty view for another).
    PushView PushOf(std::uint64_t lobby) const { return lobby != 0 && lobby == pushLobby_ ? push_ : PushView{}; }

    // The call's answer (status 0: none came; `body` its text). A lobby the server refuses (403: another token holds it) waits
    // kRefusedFor. A push's answer says whether the card moved and when LB posts again.
    void Answered(const Call& call, int status, const std::string& body = std::string(), double now = 0.0) {
        inFlight_ = false;
        if (call.kind == Kind::Up && status == 403) {
            refused_ = call.lobby;
            refusedAt_ = sentAt_;
            if (sent_ && sent_->id == call.lobby) sent_.reset();
        }
        if (!call.push || call.lobby != pushLobby_) return;
        push_.sending = false;
        const auto a = status == 200 ? ParsePush(body) : std::nullopt;
        if (!a) {
            push_.failed = true;  // LB again posts it
            return;
        }
        if (a->pushed) {
            push_.postedAt = now;
            push_.pinged = a->ping;
        }
        push_.againAt = now + (a->again > 0 ? a->again : a->pushed ? kPushEvery : 0.0);
    }
    bool InFlight() const { return inFlight_; }
    std::optional<std::uint64_t> SentLobby() const { return sent_ ? std::optional<std::uint64_t>(sent_->id) : std::nullopt; }

private:
    std::optional<Call> Begin(double now, Call call) {
        inFlight_ = true;
        inFlightPush_ = call.push;
        sentAt_ = now;
        return call;
    }
    // A press that can't go now (no lobby to post, or the server refusing it): LB again.
    void DropPush() {
        if (!pushWanted_) return;
        pushWanted_ = false;
        push_.sending = false;
        push_.failed = true;
    }
    std::optional<lobbypost::Lobby> sent_;
    std::string token_;
    std::uint64_t tokenLobby_ = 0;  // the lobby token_ is for
    double sentAt_ = -1e9;
    bool inFlight_ = false;
    std::uint64_t refused_ = 0;
    double refusedAt_ = -1e9;
    bool inFlightPush_ = false;    // the call on its way is a push
    bool pushWanted_ = false;      // LB pressed: the next up pushes
    std::uint64_t pushLobby_ = 0;  // the lobby push_ is for
    PushView push_;
};

// The LB line on the host's empty seat: "POSTED 0:42 AGO   AGAIN IN 1:18" (the user's pick "seat"; the menus' font is ASCII).
inline std::string Clock(double seconds) {
    const int s = std::max(0, static_cast<int>(seconds));
    return std::to_string(s / 60) + ":" + (s % 60 < 10 ? "0" : "") + std::to_string(s % 60);
}
inline std::string PushLine(const Poster::PushView& v, double now) {
    if (v.sending) return "POSTING...";
    std::string line;
    if (v.postedAt >= 0.0) line = "POSTED " + Clock(now - v.postedAt) + " AGO";
    if (v.againAt >= 0.0 && now < v.againAt) line += (line.empty() ? "" : "   ") + std::string("AGAIN IN ") + Clock(v.againAt - now + 0.999);
    if (line.empty() && v.failed) line = "NOT POSTED: PRESS LB AGAIN";
    return line;
}
inline bool PushReady(const Poster::PushView& v, double now) { return !v.sending && !(v.againAt >= 0.0 && now < v.againAt); }

// A "clicked" ask (a game Steam started for a lobby whose id RE5's Launcher.exe dropped): which lobby a JOIN link sent this
// place to in the last 3 minutes.
inline std::string ClickedBody() { return nlohmann::json{{"action", "clicked"}}.dump(); }
inline std::uint64_t ParseClicked(const std::string& body) {
    const auto j = nlohmann::json::parse(body, nullptr, false);
    if (!j.is_object() || !j.value("ok", false)) return 0;
    const auto it = j.find("lobby");
    if (it == j.end() || !it->is_string()) return 0;
    const std::string v = it->get<std::string>();
    if (v.empty() || v.size() > 20 || v.find_first_not_of("0123456789") != std::string::npos) return 0;
    std::uint64_t id = 0;
    for (const char c : v) {
        if (id > (~0ull - 9) / 10) return 0;
        id = id * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return (id >> 32) == 0x01860000ull ? id : 0;  // a matchmaking lobby's id (the server's steamLobby)
}

// ONLINE CO-OP's count: asked as the menu shows, again every 30 s while it does; an answer older than 90 s is not shown.
class Counter {
public:
    std::optional<std::string> Tick(double now, bool showing, const std::string& build) {
        if (!showing || build.empty()) return std::nullopt;
        if (inFlight_ && now - askedAt_ < kAnswerWait) return std::nullopt;
        if (askedAt_ > -1e8 && now - askedAt_ < kCountEvery) return std::nullopt;
        inFlight_ = true;
        askedAt_ = now;
        return CountBody(build);
    }
    // The answer: true when it changed what the rows show.
    bool Answered(double now, int status, const std::string& body) {
        inFlight_ = false;
        const auto counts = status == 200 ? ParseCounts(body) : std::nullopt;
        if (!counts) return false;
        const bool changed = !counts_ || counts_->hosts != counts->hosts || counts_->joinable != counts->joinable;
        counts_ = counts;
        at_ = now;
        return changed;
    }
    std::optional<Counts> Shown(double now) const {
        return counts_ && now - at_ <= kCountShown ? counts_ : std::nullopt;
    }

private:
    std::optional<Counts> counts_;
    double at_ = -1e9;
    double askedAt_ = -1e9;
    bool inFlight_ = false;
};

// The rows' words: QUICK JOIN "2 HOSTS NOW" (those it can join), BROWSE HOSTS "3 HOSTING" (every version's).
inline std::string QuickJoinDetail(const Counts& c) {
    return c.joinable == 1 ? "1 HOST NOW" : std::to_string(c.joinable) + " HOSTS NOW";
}
inline std::string BrowseDetail(const Counts& c) { return std::to_string(c.hosts) + " HOSTING"; }

}  // namespace rmre5::lobbypost
