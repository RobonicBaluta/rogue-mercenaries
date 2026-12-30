#pragma once

// An online arena that does not start (desk online-3, the Online: what broke workshop, 2026-12-20: "Tested furnace and it got
// stuck at preparing arena"). The user's pick, A1 "One retry, then the host picks": "After 20 seconds the arena loads again by
// itself. If it sticks again, the host chooses: ANOTHER ARENA, TRY AGAIN, or STOP AND KEEP THE RUN. No choice in 20 seconds
// takes another arena." The guest sees that the host is choosing.
//
// The host's clock runs while the party is in the match and the arena has not started. It repeats its decision over each
// guest's handshake (protocol 24, "RMQ1"), since an arena that sticks may never have had a number. Each guest answers once
// its game is ready. The load uses the map travel's own replay and a run past its first arena goes on from the save everyone made
// on the way there. Here: the host's clock, which arena takes a stuck one's place, the save changed to it, the words on both
// screens and the message. No game or network calls; the game's side is online_stuck.inc.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "online_inventory_codec.h"
#include "online_maps.h"
#include "rm/content.h"
#include "rm/routes.h"
#include "rm/run_resume.h"
#include "rm/run_state.h"

namespace rmre5::online_stuck {

// Both in the match, no arena yet, and the start no step further: a good start takes 2 to 14 s, most of it RE5's own intro
// (the logs of 2026-11-29 to 12-20), and waits up to 14 s by itself for a gun to change hands, so each step has its own 20 s.
inline constexpr double kStuckSeconds = 20.0;
inline constexpr double kPartnerSeconds = 40.0;  // the arena loaded again: the partner's game not heard of in it
inline constexpr double kChooseSeconds = 20.0;  // the host's time to choose
inline constexpr int kMaxUnattended = 2;        // arenas in a row taken by the clock; after them the run is kept instead

// ---- The host's clock ----------------------------------------------------------------------------------------------------

enum class Choice : std::uint8_t { None = 0, Another = 1, Again = 2, Stop = 3 };

/// The host's, kept across the loads until an arena starts.
class Watch {
public:
    enum class Step { Wait, Reload, Ask };
    /// Every tick while both players are in the match on `stage` and its arena has not started: Reload once after 20 s (the
    /// arena loads again by itself), Ask when it sticks again. `step`: how far the start has come (StartStep); a step further
    /// than ever in this load is no sticking, so the 20 s start again.
    Step Tick(int stage, double now, int step = 0) {
        if (asking_) return Step::Wait;
        if (stage != stage_) {
            stage_ = stage;
            retried_ = false;
            since_ = -1.0;
        }
        if (since_ < 0.0 || step > step_) {
            since_ = now;
            step_ = step;
        }
        if (now - since_ < kStuckSeconds) return Step::Wait;
        since_ = -1.0;
        step_ = 0;
        if (std::find(stuck_.begin(), stuck_.end(), stage) == stuck_.end()) stuck_.push_back(stage);
        if (!retried_) {
            retried_ = true;
            return Step::Reload;
        }
        asking_ = true;
        askedAt_ = now;
        return Step::Ask;
    }
    /// The match is not one to wait in now (a load, the link gone): the 20 s start again with the next.
    void Pause() {
        since_ = -1.0;
        step_ = 0;
        asking_ = false;
    }
    /// The arena runs (or the run is over): a later one that sticks starts from its own retry.
    void Started() { *this = {}; }
    bool Fresh() const { return stage_ < 0; }

    bool asking() const { return asking_; }
    double Left(double now) const { return asking_ ? std::clamp(kChooseSeconds - (now - askedAt_), 0.0, kChooseSeconds) : 0.0; }
    double Waited(double now) const { return since_ >= 0.0 ? now - since_ : 0.0; }
    /// What the 20 s without a choice take: another arena when there is one, else (or after two taken that way in a row: nobody
    /// is there) the run is kept.
    Choice Unchosen(bool another) const { return another && unattended_ < kMaxUnattended ? Choice::Another : Choice::Stop; }
    /// The host's pick while asked (None: none yet), or its 20 s over: what to do now, once. TRY AGAIN's load asks again at
    /// once when it sticks; another arena has a retry of its own.
    Choice Take(Choice picked, bool another, double now) {
        if (!asking_ || (picked == Choice::Another && !another)) picked = Choice::None;
        if (!asking_) return Choice::None;
        if (picked == Choice::None) {
            if (Left(now) > 0.0) return Choice::None;
            picked = Unchosen(another);
            ++unattended_;
        } else {
            unattended_ = 0;
        }
        asking_ = false;
        since_ = -1.0;
        step_ = 0;
        return picked;
    }
    /// The arenas that stuck since one last started: none of them takes another's place.
    const std::vector<int>& stuck() const { return stuck_; }

private:
    int stage_ = -1;
    bool retried_ = false, asking_ = false;
    double since_ = -1.0, askedAt_ = -1.0;
    int step_ = 0;
    int unattended_ = 0;
    std::vector<int> stuck_;
};

/// How far an arena's start has come, for the clock: RE5's match running with both players in it (`running`), both games in the
/// arena's exchange (`exchange`), the run bound to it (`bound`), then each phase of the two bags (`bags`: the startup's own count).
constexpr int StartStep(bool running, bool exchange, bool bound, int bags) {
    return !running ? 0 : !exchange ? 1 : !bound ? 2 : 3 + (bags > 0 ? bags : 0);
}

// ---- Another arena in its place --------------------------------------------------------------------------------------------

inline bool In(const std::vector<int>& list, int key) { return std::find(list.begin(), list.end(), key) != list.end(); }

/// The maps of `pool` a run's first arena can be in place of `stage`: none that stuck, no boss's, those of its level first.
inline std::vector<int> OtherFirstArenas(const rm::Content& content, const std::vector<int>& pool, int stage, const std::vector<int>& stuck) {
    std::vector<int> any, fitting;
    const auto& threat = content.economy().enemy_threat;
    for (const int key : pool) {
        const rm::MapDef* map = content.FindMapByStage(key);
        if (map == nullptr || map->boss || key == stage || In(stuck, key) || rm::SharesStage(content, key, stage)) continue;
        any.push_back(key);
        if (const int level = threat.Level(1, 1); level <= 0 || threat.table.Lowest(*map) <= level) fitting.push_back(key);
    }
    return fitting.empty() ? any : fitting;
}

/// The maps that can take the next arena's place in a saved online run (HostSession::SaveResume), of its own kind: for a boss
/// the other bosses of its place on the run map, or of its length; for a champion a map with one; else a map of its level
/// from `pool`, not one just before or after it. None for a save that goes back to a reward, or a co-op daily (its arenas are
/// the day's, the same for everyone).
inline std::vector<int> OtherArenas(const rm::Content& content, std::string_view saved, const std::vector<int>& pool,
                                    const std::vector<int>& bosses, const std::vector<int>& stuck) {
    std::vector<int> out;
    const nlohmann::json j = nlohmann::json::parse(saved, nullptr, false);
    if (!j.is_object() || !j.contains("run") || !j["run"].is_string() || j.contains("cleared")) return out;
    rm::RunState run;
    if (!rm::ParseRunResume(j["run"].get<std::string>(), run).ok() || !run.daily_date.empty()) return out;
    const auto& layers = run.run_map.layers;
    if (run.map_layer < 0 || static_cast<std::size_t>(run.map_layer) >= layers.size()) return out;
    const auto layer = static_cast<std::size_t>(run.map_layer);
    if (run.map_node < 0 || static_cast<std::size_t>(run.map_node) >= layers[layer].size()) return out;
    const rm::RunMapNode& node = layers[layer][static_cast<std::size_t>(run.map_node)];
    const rm::MapDef* here = content.FindMapByStage(node.map_key);
    const auto usable = [&](int key) {
        return key >= 0 && key != node.map_key && !In(stuck, key) && !In(out, key) && !rm::SharesStage(content, key, node.map_key);
    };
    const auto& eco = content.economy();
    if (here != nullptr && here->boss) {
        const auto boss = [&](int key) {
            const rm::MapDef* map = content.FindMapByStage(key);
            if (map != nullptr && map->boss && In(bosses, key) && usable(key)) out.push_back(key);
        };
        for (const rm::RunMapNode& other : layers[layer]) boss(other.map_key);
        if (!out.empty()) return out;
        if (const auto* tier = eco.ladder.TierAt(run.length_id, run.arena_index + 1)) {
            boss(tier->easy_boss);
            for (const int key : tier->hard_bosses) boss(key);
        }
        return out;
    }
    const rm::RouteDef* route = content.FindRoute(node.route_id);
    const int level = eco.enemy_threat.Level(run.map_layer + 1, route != nullptr ? route->difficulty_tier : 1);
    std::vector<int> fitting;
    for (const int key : pool) {
        const rm::MapDef* map = content.FindMapByStage(key);
        if (map == nullptr || map->boss || !usable(key)) continue;
        if (node.champion && eco.champions.For(*map, true) == nullptr) continue;
        if (level > 0 && eco.enemy_threat.table.Lowest(*map) > level) continue;
        fitting.push_back(key);
        bool beside = false;
        for (std::size_t l = layer > 0 ? layer - 1 : 0; l < std::min(layer + 2, layers.size()); ++l)
            for (const rm::RunMapNode& other : layers[l])
                beside = beside || other.map_key == key || rm::SharesStage(content, other.map_key, key);
        if (!beside) out.push_back(key);
    }
    return out.empty() ? fitting : out;
}

/// That save with its next arena on `to` in place of `from`, its own look gone (nothing else of the run changes). Empty when
/// the save is not one that goes on at `from`.
inline std::optional<std::string> WithArena(std::string_view saved, int from, int to) {
    try {
        nlohmann::json j = nlohmann::json::parse(saved, nullptr, false);
        if (!j.is_object() || !j.contains("run") || !j["run"].is_string() || j.contains("cleared") || to < 0) return std::nullopt;
        nlohmann::json run = nlohmann::json::parse(j["run"].get<std::string>(), nullptr, false);
        if (!run.is_object()) return std::nullopt;
        nlohmann::json& node = run.at("run_map").at(run.at("map_layer").get<std::size_t>()).at(run.at("map_node").get<std::size_t>());
        if (node.at("map_key").get<int>() != from) return std::nullopt;
        node["map_key"] = to;
        node["look"] = "";
        j["run"] = run.dump();
        return j.dump();
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

/// A player's own part of it (SaveOnlineContinuation's JSON) on that arena.
inline std::optional<std::string> PartWithArena(std::string_view own, int to) {
    nlohmann::json j = nlohmann::json::parse(own, nullptr, false);
    if (!j.is_object() || !j.contains("stage") || to < 0 || (j.contains("won") && j["won"] == true)) return std::nullopt;
    j["stage"] = to;
    return j.dump();
}

// ---- The words -------------------------------------------------------------------------------------------------------------

inline std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
inline int Seconds(double left) { return std::max(0, static_cast<int>(std::ceil(left))); }

/// The host's card, as the workshop drew it: "FURNACE WON'T START", its rows, the seconds on the row the clock would take.
struct Card {
    std::string title, help;
    struct Row {
        Choice choice = Choice::None;
        std::string label, detail, help;
    };
    std::vector<Row> rows;
};
/// `another`: the arena that would take its place ("": none can); `keeps`: the run goes on later from here.
inline Card HostCard(const std::string& arena, const std::string& another, bool keeps, Choice unchosen, double left, int players = 2) {
    Card card;
    card.title = Upper(arena) + " WON'T START";
    const std::string why = players == 4 ? "Your team can see the highlighted action. Only you can choose."
        : players == 3 ? "Your team sees the time left. Only you can choose."
        : "It loaded twice and stayed stuck. Your partner sees that you\nare choosing.";
    const auto add = [&](Choice choice, std::string label, const std::string& help) {
        Card::Row row{choice, std::move(label), {}, help + "\n" + why};
        if (choice == unchosen) row.detail = "IN " + std::to_string(Seconds(left));
        card.rows.push_back(std::move(row));
    };
    if (!another.empty()) add(Choice::Another, "ANOTHER ARENA", "The run goes on in " + another + " instead.");
    add(Choice::Again, "TRY " + Upper(arena) + " AGAIN", "Loads the same arena once more.");
    if (players > 2) add(Choice::Stop, keeps ? "STOP AND KEEP THE RUN" : "STOP",
        keeps ? "Everyone returns to ONLINE CO-OP. Continue from this checkpoint." : "Everyone returns to ONLINE CO-OP.");
    else if (keeps) add(Choice::Stop, "STOP AND KEEP THE RUN", "Both of you go back to ONLINE CO-OP; CONTINUE ONLINE RUN\ngoes on from here.");
    else add(Choice::Stop, "STOP", "Both of you go back to ONLINE CO-OP.");
    return card;
}
/// The guest's, while the host chooses.
inline std::string GuestTitle(const std::string& arena) { return Upper(arena) + " WON'T START"; }
inline std::string GuestLine(double left) { return "Your host is choosing: another arena, the same one again, or stop. " + std::to_string(Seconds(left)) + " s."; }
/// The corner card's line while it loads.
inline std::string LoadLine(const std::string& stuck, const std::string& next, bool another) {
    return another ? stuck + " did not start: " + next + " instead." : stuck + " did not start: loading it again.";
}

// ---- The message -------------------------------------------------------------------------------------------------------------

enum class Act : std::uint8_t { None = 0, Reload = 1, Choosing = 2, Stop = 3 };

/// Host -> guest.
struct Note {
    std::uint16_t serial = 0;  // one more for each of the host's decisions (0: none yet this match)
    Act act = Act::None;
    int stuck = -1;            // the arena that would not start (its online key)
    int stage = -1;            // Reload: the arena both load now
    std::uint16_t leftTenths = 0;  // Choosing: the host's time left
    bool committed = false;  // groups: all guests answered and any host save succeeded
    Choice highlight = Choice::None;
    Choice timeout = Choice::None;
    bool operator==(const Note&) const = default;
};
inline std::string GuestLine(double left, int players, const Note& note) {
    if (players < 3) return GuestLine(left);
    const auto seconds = std::to_string(Seconds(left)) + " s";
    if (players == 3 || note.timeout == Choice::None) return "P1 is choosing. " + seconds + " left.";
    const auto action = [](Choice c) {
        return c == Choice::Another ? "another arena" : c == Choice::Again ? "retry" : c == Choice::Stop ? "stop" : "choosing";
    };
    const auto heading = note.highlight == Choice::None ? std::string("P1 is choosing") : std::string("P1 highlights ") + action(note.highlight);
    return heading + ". In " + seconds + " - " + action(note.timeout) + ".";
}
/// Guest -> host: the note it answers and whether its game is ready to load.
struct Answer {
    std::uint16_t serial = 0;
    bool ready = false;  // false: it cannot load that arena here
    bool operator==(const Answer&) const = default;
};
struct Message {
    std::uint32_t sequence = 0;
    bool fromHost = false;
    Note note;      // fromHost
    Answer answer;  // !fromHost
    bool operator==(const Message&) const = default;
};

// Peer indices match the transport's independent guest links. Repeat even when one link misses a send.
template<class Send>
inline void TellGuests(int players, const Message& m, Send send) {
    for (int p = 0; p < players - 1; ++p) send(p, m);
}

enum class Replies { Waiting, Ready, Refused, TimedOut };
inline constexpr double kAnswerSeconds = 8.0;
template<class Latest>
inline Replies CheckReplies(int players, std::uint16_t serial, double elapsed, Latest latest) {
    if (!serial || players < 2 || players > 4) return Replies::Refused;
    bool all = true;
    for (int p = 0; p < players - 1; ++p) {
        const auto m = latest(p);
        if (!m || m->fromHost || m->answer.serial != serial) all = false;
        else if (!m->answer.ready) return Replies::Refused;
    }
    if (all) return Replies::Ready;
    return elapsed > kAnswerSeconds ? Replies::TimedOut : Replies::Waiting;
}

// A pair retains the original fallback. In a group a quick guest must not end the match before slower guests answer.
inline bool CanEnd(int players, std::uint16_t serial, const std::optional<Message>& m) {
    return players == 2 || (m && m->fromHost && m->note.act == Act::Reload && m->note.serial == serial && m->note.committed);
}

inline constexpr std::uint16_t kProtocol = 24;
inline constexpr std::size_t kPacketSize = 64;
inline constexpr std::uint64_t kBindingEpoch = 1;  // the handshake's own: no arena's
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

inline bool Valid(const Note& n) {
    if (n.serial == 0 || n.act == Act::None || n.act > Act::Stop || !online_maps::Supported(n.stuck)) return false;
    if (n.committed && n.act != Act::Reload) return false;
    if (n.highlight != Choice::None || n.timeout != Choice::None) {
        if (n.act != Act::Choosing || n.highlight > Choice::Stop ||
            (n.timeout != Choice::Stop && n.timeout != Choice::Another)) return false;
    }
    if (n.act == Act::Reload ? !online_maps::Supported(n.stage) : n.stage != -1) return false;
    return n.act == Act::Choosing ? n.leftTenths <= static_cast<std::uint16_t>(kChooseSeconds * 10.0) : n.leftTenths == 0;
}
inline bool Valid(const Message& m) {
    if (!m.sequence) return false;
    return m.fromHost ? Valid(m.note) && m.answer == Answer{} : m.answer.serial != 0 && m.note == Note{};
}

/// The wire: 15, the slot, protocol 24, 0, "RMQ1", the two challenges, the binding's number, the sequence; the direction (1 the
/// host's, 2 the guest's), then the host's act, serial, the stuck arena, the one to load and the tenths left, or the guest's
/// serial and whether it is ready. Byte 50 releases a group reload. Bytes 51 and 52 mirror a squad choice and timeout.
inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || b.epoch != kBindingEpoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'Q'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, b.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.fromHost ? 1 : 2;
    if (m.fromHost) {
        p[37] = static_cast<std::uint8_t>(m.note.act);
        Write16(p.data() + 38, m.note.serial);
        // A fan map both PCs have as its place in the session (2026-12-28, online_maps::PartnerKey): its key is each PC's own.
        Write32(p.data() + 40, static_cast<std::uint32_t>(online_maps::PartnerKey(m.note.stuck)));
        Write32(p.data() + 44, static_cast<std::uint32_t>(online_maps::PartnerKey(m.note.stage)));
        Write16(p.data() + 48, m.note.leftTenths);
        p[50] = m.note.committed ? 1 : 0;
        p[51] = static_cast<std::uint8_t>(m.note.highlight);
        p[52] = static_cast<std::uint8_t>(m.note.timeout);
    } else {
        p[37] = m.answer.ready ? 1 : 2;
        Write16(p.data() + 38, m.answer.serial);
    }
    return true;
}

/// Decoded with this machine's binding, then encoded again as the peer would have: the envelope, the direction and every
/// unused byte must match.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    using namespace online_inventory;
    if (p[36] != 1 && p[36] != 2) return false;
    Message m;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = p[36] == 1;
    if (m.fromHost) {
        m.note.act = static_cast<Act>(p[37]);
        m.note.serial = Read16(p.data() + 38);
        m.note.stuck = online_maps::FromPartnerKey(static_cast<int>(Read32(p.data() + 40)));
        m.note.stage = online_maps::FromPartnerKey(static_cast<int>(Read32(p.data() + 44)));
        m.note.leftTenths = Read16(p.data() + 48);
        m.note.committed = p[50] == 1;
        m.note.highlight = static_cast<Choice>(p[51]);
        m.note.timeout = static_cast<Choice>(p[52]);
    } else {
        m.answer.ready = p[37] == 1;
        m.answer.serial = Read16(p.data() + 38);
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the peer's newest message of this match's handshake (an older one changes nothing).
struct Inbox {
    Message latest{};
    bool Accept(const Message& m) {
        if (!Valid(m) || m.sequence <= latest.sequence) return false;
        latest = m;
        return true;
    }
};

}  // namespace rmre5::online_stuck
