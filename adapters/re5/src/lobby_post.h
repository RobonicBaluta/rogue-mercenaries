#pragma once
// Public Rogue lobbies on the leaderboards' server (desk online-2, the Online: The Next Things workshop, 2026-12-19, F1 "post":
// "a hosts count on ONLINE CO-OP and Quick Join that hosts when nobody is, plus the Discord post per public lobby through the
// server and the bot (L1)"). The game's public host says its lobby is up (server/supabase/functions/lobbies "up", every 60 s
// and at once on a change) and gone when it ends ("down"); ONLINE CO-OP asks how many are up ("count") for its rows. The game
// never talks to Discord: the bot reads the lobbies their hosts let it post. A player's first public online play asks first
// (L1: "A player's first public host asks before their name is posted"); until then a lobby only counts, unnamed and unposted.
// Pure: the calls' bodies and when to make them; mod.cpp sends them through boardnet.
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
    bool operator==(const Lobby&) const = default;
};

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

inline std::string UpBody(const Lobby& l, const std::string& token) {
    const bool post = l.consent == Consent::Name || l.consent == Consent::Anon;
    nlohmann::json j = {
        {"action", "up"}, {"lobby", std::to_string(l.id)}, {"token", token}, {"build", l.build}, {"version", l.version},
        {"test", l.test}, {"state", Key(l.state)}, {"arena", l.arena}, {"arenas", l.arenas}, {"ascension", l.ascension},
        {"wear", l.wear}, {"post", post},
    };
    if (l.stage >= 0) j["stage"] = l.stage;
    if (l.consent == Consent::Name && !l.name.empty()) j["name"] = l.name;  // the name only with the host's OK to post it
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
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
    };

    std::optional<Call> Tick(double now, const std::optional<Lobby>& current) {
        if (inFlight_) {
            if (now - sentAt_ < kAnswerWait) return std::nullopt;
            inFlight_ = false;  // no answer: the next call goes
        }
        // A lobby ended, or another one began: the old one goes first.
        if (sent_ && (!current || current->id != sent_->id)) {
            Call call{Kind::Down, DownBody(sent_->id, token_), sent_->id};
            sent_.reset();
            refused_ = 0;
            return Begin(now, std::move(call));
        }
        if (!current || current->id == 0) return std::nullopt;
        if (current->id == refused_ && now - refusedAt_ < kRefusedFor) return std::nullopt;
        // One token a lobby: the same lobby back after its down (a down the server never got) is still this game's.
        if (!sent_ && current->id != tokenLobby_) {
            token_ = NewToken();
            tokenLobby_ = current->id;
        }
        const bool changed = !sent_ || !(*sent_ == *current);
        // A new lobby goes at once; a change at most every 5 s; the same every 60 s.
        if (sent_ && !(changed && now - sentAt_ >= kChangeAfter) && now - sentAt_ < kUpEvery) return std::nullopt;
        sent_ = current;
        return Begin(now, Call{Kind::Up, UpBody(*current, token_), current->id});
    }

    // The call's answer (status 0: none came). A lobby the server refuses (403: another token holds it) waits kRefusedFor.
    void Answered(const Call& call, int status) {
        inFlight_ = false;
        if (call.kind == Kind::Up && status == 403) {
            refused_ = call.lobby;
            refusedAt_ = sentAt_;
            if (sent_ && sent_->id == call.lobby) sent_.reset();
        }
    }
    bool InFlight() const { return inFlight_; }
    std::optional<std::uint64_t> SentLobby() const { return sent_ ? std::optional<std::uint64_t>(sent_->id) : std::nullopt; }

private:
    std::optional<Call> Begin(double now, Call call) {
        inFlight_ = true;
        sentAt_ = now;
        return call;
    }
    std::optional<lobbypost::Lobby> sent_;
    std::string token_;
    std::uint64_t tokenLobby_ = 0;  // the lobby token_ is for
    double sentAt_ = -1e9;
    bool inFlight_ = false;
    std::uint64_t refused_ = 0;
    double refusedAt_ = -1e9;
};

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
