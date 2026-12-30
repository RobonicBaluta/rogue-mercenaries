#pragma once

// The online run's screens as solo's (2026-12-21, desk online-screens-as-solo-s-stage-clear-run, the "Online: the same run as
// solo" workshop's V): online the vote showed the road so far and the next choices, every node tier 1, and the run's end was
// RUN COMPLETE and a toast. The host's run has the whole map and every arena's result, so it sends them in the intermission's
// view (format 13; 14 since L): the map for the vote (RunMap) and the run's summary at its end (RunEnd). Neither carries a name: each PC
// names the maps, bosses, stops and looks from its own content (the handshake's content hash makes it the host's), then draws
// solo's own run map (runmapview::Make) and run end (runend::Build) from them. Plain data and bytes, no engine.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "online_maps.h"
#include "online_nightmare.h"
#include "rm/content.h"
#include "rm/routes.h"
#include "rm/run_state.h"

namespace rmre5::online_screens {

// ---- the run map -------------------------------------------------------------------------------------------------------
constexpr std::size_t kMapLayers = 24;  // a 12-arena run with its finale is 13; past this the vote keeps the road alone
constexpr std::size_t kMapWidth = 8;    // a node's `next` is a byte of bits
constexpr std::uint8_t kNodeStop = 1, kNodeNightmare = 2, kNodeCult = 4;
constexpr std::uint8_t kPlus = 0x10;      // a layer's letter with S+
constexpr std::uint8_t kNone = 0xFF;      // no current node
constexpr std::uint16_t kNoStage = 0xFFFF;

struct MapNode {
    int stage = -1;           // its map's key (-1: none, as a "?" stop's may be)
    std::uint8_t tier = 0;    // its route's difficulty tier (0: unknown)
    std::uint8_t flags = 0;   // kNodeStop, kNodeNightmare, kNodeCult
    std::uint8_t look = 0;    // its look's place in economy.json's map_looks from 1 (0: the map as it is)
    std::uint8_t next = 0;    // bit i: it leads to node i of the next layer
    std::uint8_t choice = 0;  // the vote's row that leads here, plus one (0: none)
    // A Nightmare's traits (online_nightmare::TraitMask; NIGHTMARE online, view format 18, 2026-12-23), with kNodeNightmare: each PC
    // names its mutators and says what it does from its own content. 0: none.
    std::uint8_t traits = 0;
    bool operator==(const MapNode&) const = default;
};
struct MapLayer {
    std::vector<MapNode> nodes;
    // The layer's result, as solo's map reads it (runmapview::Make): the first node whose map it was played on plus one (0: none
    // of them), its letter (rm::Rating plus one, with kPlus; 0: no result yet) and the stop met there (its place in stops.json
    // plus one; 0: none).
    std::uint8_t played = 0, letter = 0, stop = 0;
    bool operator==(const MapLayer&) const = default;
};
struct RunMap {
    std::vector<MapLayer> layers;  // empty: none sent
    std::uint8_t here = kNone, hereNode = kNone;  // the current node
    std::uint8_t ascension = 0;                   // the run's level, under the map as solo's says it
    bool operator==(const RunMap&) const = default;
};

// A map's key in the two bytes (2026-12-28, fan maps online): a fan map both PCs have as its place in the session
// (online_maps::PartnerKey), each PC's own key for it read back; a fan map of this PC's alone as none.
inline std::uint16_t WireStage(int stage) {
    const int key = stage < 0 ? -1 : online_maps::PartnerKey(stage);
    return static_cast<std::uint16_t>(key < 0 || key >= kNoStage ? kNoStage : key);
}
inline int StageOfWire(std::uint16_t stage) { return stage == kNoStage ? -1 : online_maps::FromPartnerKey(stage); }

constexpr std::size_t kNodeBytes = 8;  // 7 until the Nightmare's traits (format 18)
inline std::size_t MapBytes(const RunMap& m) {
    if (m.layers.empty()) return 1;
    std::size_t n = 4;
    for (const MapLayer& l : m.layers) n += 4 + l.nodes.size() * kNodeBytes;
    return n;
}

// Each node in its bounds, its links to nodes that exist, the current node and each result's node among the layer's.
inline bool ValidMap(const RunMap& m, std::size_t rows) {
    if (m.layers.empty()) return m.here == kNone && m.hereNode == kNone && m.ascension == 0;
    if (m.layers.size() > kMapLayers || (m.here == kNone) != (m.hereNode == kNone)) return false;
    if (m.here != kNone && (m.here >= m.layers.size() || m.hereNode >= m.layers[m.here].nodes.size())) return false;
    for (std::size_t l = 0; l < m.layers.size(); ++l) {
        const MapLayer& layer = m.layers[l];
        if (layer.nodes.empty() || layer.nodes.size() > kMapWidth || layer.played > layer.nodes.size()) return false;
        const int rating = layer.letter & 0x0F;
        if ((layer.letter & ~(0x0F | kPlus)) || (layer.letter && (rating < 1 || rating > 4)) ||
            (!layer.letter && (layer.played || layer.stop))) return false;
        const std::size_t after = l + 1 < m.layers.size() ? m.layers[l + 1].nodes.size() : 0;
        for (const MapNode& node : layer.nodes) {
            if (node.stage < -1 || node.stage >= kNoStage || (node.flags & ~(kNodeStop | kNodeNightmare | kNodeCult)) ||
                node.choice > rows || (after < 8 && (node.next >> after) != 0) || !online_nightmare::ValidMask(node.traits) ||
                (node.traits != 0 && !(node.flags & kNodeNightmare))) return false;
        }
    }
    return true;
}

inline bool PutMap(std::uint8_t*& t, const std::uint8_t* end, const RunMap& m) {
    if (static_cast<std::size_t>(end - t) < MapBytes(m)) return false;
    *t++ = static_cast<std::uint8_t>(m.layers.size());
    if (m.layers.empty()) return true;
    *t++ = m.here; *t++ = m.hereNode; *t++ = m.ascension;
    for (const MapLayer& l : m.layers) {
        *t++ = static_cast<std::uint8_t>(l.nodes.size()); *t++ = l.played; *t++ = l.letter; *t++ = l.stop;
        for (const MapNode& n : l.nodes) {
            const auto stage = WireStage(n.stage);
            *t++ = static_cast<std::uint8_t>(stage & 0xFF); *t++ = static_cast<std::uint8_t>(stage >> 8);
            *t++ = n.tier; *t++ = n.flags; *t++ = n.look; *t++ = n.next; *t++ = n.choice; *t++ = n.traits;
        }
    }
    return true;
}

// What PutMap wrote: false on a short block (the caller checks ValidMap and what follows).
inline bool GetMap(const std::uint8_t*& t, const std::uint8_t* end, RunMap& m) {
    m = {};
    if (t >= end) return false;
    const std::size_t layers = *t++;
    if (!layers) return true;
    if (layers > kMapLayers || end - t < 3) return false;
    m.here = *t++; m.hereNode = *t++; m.ascension = *t++;
    for (std::size_t l = 0; l < layers; ++l) {
        if (end - t < 4) return false;
        MapLayer layer;
        const std::size_t count = *t++;
        layer.played = *t++; layer.letter = *t++; layer.stop = *t++;
        if (!count || count > kMapWidth || static_cast<std::size_t>(end - t) < count * kNodeBytes) return false;
        for (std::size_t i = 0; i < count; ++i) {
            MapNode n;
            n.stage = StageOfWire(static_cast<std::uint16_t>(t[0] | (t[1] << 8)));
            n.tier = t[2]; n.flags = t[3]; n.look = t[4]; n.next = t[5]; n.choice = t[6]; n.traits = t[7];
            t += kNodeBytes;
            layer.nodes.push_back(n);
        }
        m.layers.push_back(std::move(layer));
    }
    return true;
}

// ---- the run's end -----------------------------------------------------------------------------------------------------
constexpr std::size_t kEndArenas = 24;
constexpr std::uint8_t kArenaBoss = 1, kArenaClean = 2, kArenaPlus = 4, kArenaCut = 8;
constexpr std::uint8_t kEndEndless = 1, kEndCompleted = 2, kEndWallets = 4;

// What the run earned and spent and what was left, the team's or one player's.
struct EndPurse {
    std::uint64_t earned = 0, spent = 0;
    std::uint32_t left = 0;
    bool operator==(const EndPurse&) const = default;
};

struct EndArena {
    int stage = -1;               // the map it was played on (-1: unknown, a stop's)
    std::uint8_t flags = 0;       // kArenaBoss, kArenaClean, kArenaPlus, kArenaCut
    std::uint8_t rating = 0;      // rm::Rating plus one
    std::uint8_t stop = 0;        // a "?" stop met in its place: its place in stops.json plus one
    std::uint32_t score = 0, par = 0;
    std::uint16_t seconds = 0, kills = 0;
    bool operator==(const EndArena&) const = default;
};
struct RunEnd {
    bool known = false;
    std::uint8_t flags = 0;       // kEndEndless, kEndCompleted
    std::uint8_t arenaCount = 0;  // the run's length
    std::uint8_t ascension = 0;
    std::uint32_t seconds = 0, kills = 0;
    std::uint64_t naira = 0, spent = 0;  // the Naira the run earned and spent
    // Each player's part for their run's end's feats (2026-12-21, the workshop's L; format 14): bit i, seat i bought something
    // in a shop (a run that went on from a save: both); the curses each carried; the team's purse at the end.
    std::uint8_t bought = 0;
    std::array<std::uint8_t, 2> curses{};
    std::uint32_t nairaLeft = 0;
    std::vector<EndArena> arenas;        // each cleared arena's result, in order
    // Each player's own Naira (2026-12-21, own wallets; kEndWallets): naira, spent and nairaLeft are the two together then.
    std::optional<std::array<EndPurse, 2>> wallets;
    EndPurse PurseOf(int seat) const {
        return wallets && (seat == 0 || seat == 1) ? (*wallets)[static_cast<std::size_t>(seat)] : EndPurse{naira, spent, nairaLeft};
    }
    bool operator==(const RunEnd&) const = default;
};
constexpr std::size_t kEndHead = 1 + 4 + 8 + 16 + 7, kEndArenaBytes = 17, kEndWalletBytes = 2 * 20;

inline std::size_t EndBytes(const RunEnd& e) { return e.known ? kEndHead + e.arenas.size() * kEndArenaBytes + (e.wallets ? kEndWalletBytes : 0) : 1; }

inline bool ValidEnd(const RunEnd& e) {
    if (!e.known) return e == RunEnd{};
    if (e.arenas.size() > kEndArenas || (e.flags & ~(kEndEndless | kEndCompleted | kEndWallets)) || (e.bought & ~3u) ||
        ((e.flags & kEndWallets) != 0) != e.wallets.has_value()) return false;
    for (const EndArena& a : e.arenas) {
        if (a.stage < -1 || a.stage >= kNoStage || (a.flags & ~(kArenaBoss | kArenaClean | kArenaPlus | kArenaCut)) ||
            a.rating < 1 || a.rating > 4) return false;
    }
    return true;
}

inline void Put32(std::uint8_t*& t, std::uint32_t v) { for (int i = 0; i < 4; ++i) *t++ = static_cast<std::uint8_t>(v >> (8 * i)); }
inline void Put64(std::uint8_t*& t, std::uint64_t v) { for (int i = 0; i < 8; ++i) *t++ = static_cast<std::uint8_t>(v >> (8 * i)); }
inline std::uint32_t Get32(const std::uint8_t*& t) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(*t++) << (8 * i);
    return v;
}
inline std::uint64_t Get64(const std::uint8_t*& t) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(*t++) << (8 * i);
    return v;
}

inline bool PutEnd(std::uint8_t*& t, const std::uint8_t* end, const RunEnd& e) {
    if (static_cast<std::size_t>(end - t) < EndBytes(e)) return false;
    *t++ = e.known ? 1 : 0;
    if (!e.known) return true;
    *t++ = e.flags; *t++ = e.arenaCount; *t++ = e.ascension; *t++ = static_cast<std::uint8_t>(e.arenas.size());
    Put32(t, e.seconds); Put32(t, e.kills); Put64(t, e.naira); Put64(t, e.spent);
    *t++ = e.bought; *t++ = e.curses[0]; *t++ = e.curses[1]; Put32(t, e.nairaLeft);
    for (const EndArena& a : e.arenas) {
        const auto stage = WireStage(a.stage);
        *t++ = static_cast<std::uint8_t>(stage & 0xFF); *t++ = static_cast<std::uint8_t>(stage >> 8);
        *t++ = a.flags; *t++ = a.rating; *t++ = a.stop;
        Put32(t, a.score); Put32(t, a.par);
        *t++ = static_cast<std::uint8_t>(a.seconds & 0xFF); *t++ = static_cast<std::uint8_t>(a.seconds >> 8);
        *t++ = static_cast<std::uint8_t>(a.kills & 0xFF); *t++ = static_cast<std::uint8_t>(a.kills >> 8);
    }
    if (e.wallets) {
        for (const EndPurse& w : *e.wallets) { Put64(t, w.earned); Put64(t, w.spent); Put32(t, w.left); }
    }
    return true;
}

inline bool GetEnd(const std::uint8_t*& t, const std::uint8_t* end, RunEnd& e) {
    e = {};
    if (t >= end) return false;
    const std::uint8_t flag = *t++;
    if (!flag) return true;
    if (flag != 1 || static_cast<std::size_t>(end - t) < kEndHead - 1) return false;
    e.known = true;
    e.flags = *t++; e.arenaCount = *t++; e.ascension = *t++;
    const std::size_t count = *t++;
    e.seconds = Get32(t); e.kills = Get32(t); e.naira = Get64(t); e.spent = Get64(t);
    e.bought = *t++; e.curses[0] = *t++; e.curses[1] = *t++; e.nairaLeft = Get32(t);
    if (count > kEndArenas || static_cast<std::size_t>(end - t) < count * kEndArenaBytes) return false;
    for (std::size_t i = 0; i < count; ++i) {
        EndArena a;
        a.stage = StageOfWire(static_cast<std::uint16_t>(t[0] | (t[1] << 8)));
        a.flags = t[2]; a.rating = t[3]; a.stop = t[4];
        t += 5;
        a.score = Get32(t); a.par = Get32(t);
        a.seconds = static_cast<std::uint16_t>(t[0] | (t[1] << 8));
        a.kills = static_cast<std::uint16_t>(t[2] | (t[3] << 8));
        t += 4;
        e.arenas.push_back(a);
    }
    if (e.flags & kEndWallets) {
        if (static_cast<std::size_t>(end - t) < kEndWalletBytes) return false;
        for (EndPurse& w : e.wallets.emplace()) { w.earned = Get64(t); w.spent = Get64(t); w.left = Get32(t); }
    }
    return true;
}

// ---- names from this PC's content --------------------------------------------------------------------------------------
inline std::string ArenaName(const rm::Content& c, int stage) {
    const rm::MapDef* map = stage >= 0 ? c.FindMapByStage(stage) : nullptr;
    return map != nullptr ? map->name : std::string();
}
inline std::string BossName(const rm::Content& c, int stage) {
    const rm::MapDef* map = stage >= 0 ? c.FindMapByStage(stage) : nullptr;
    return map != nullptr && map->boss ? map->boss->name : std::string();
}
inline std::uint8_t StopCode(const rm::Content& c, const std::string& id) {
    if (id.empty()) return 0;
    const auto& stops = c.stops().stops;
    for (std::size_t i = 0; i < stops.size() && i < 254; ++i) {
        if (stops[i].id == id) return static_cast<std::uint8_t>(i + 1);
    }
    return 0;
}
inline const rm::StopDef* StopOf(const rm::Content& c, std::uint8_t code) {
    const auto& stops = c.stops().stops;
    return code > 0 && code <= stops.size() ? &stops[code - 1u] : nullptr;
}
inline std::uint8_t LookCode(const rm::Content& c, const std::string& name) {
    if (name.empty()) return 0;
    const auto& looks = c.economy().map_looks.looks;
    for (std::size_t i = 0; i < looks.size() && i < 254; ++i) {
        if (looks[i].name == name) return static_cast<std::uint8_t>(i + 1);
    }
    return 0;
}
inline std::string LookName(const rm::Content& c, std::uint8_t code) {
    const auto& looks = c.economy().map_looks.looks;
    return code > 0 && code <= looks.size() ? looks[code - 1u].name : std::string();
}
inline std::uint8_t RatingCode(rm::Rating r) { return static_cast<std::uint8_t>(1 + static_cast<int>(r)); }
// The map a result was played on: its layer's node of that name, else the content's map of that name (-1: none).
inline int StageOf(const rm::Content& c, const std::vector<std::vector<rm::RunMapNodeView>>& layers, const rm::ArenaResult& r) {
    if (r.arena_name.empty()) return -1;
    const auto l = static_cast<std::size_t>(r.arena - 1);
    if (r.arena >= 1 && l < layers.size()) {
        for (const rm::RunMapNodeView& v : layers[l]) {
            if (v.map_key >= 0 && v.arena_name == r.arena_name) return v.map_key;
        }
    }
    for (const rm::MapDef& m : c.maps()) {
        if (m.name == r.arena_name) return m.stage;
    }
    return -1;
}

// ---- the host: its run as the wire's ------------------------------------------------------------------------------------
// The run map as the host's snapshot has it (RunSnapshot::run_map), the run's results and its route choices (in the order the
// vote's rows list them). Empty when it has more layers or wider ones than the wire takes.
inline RunMap MapOf(const rm::Content& c, const std::vector<std::vector<rm::RunMapNodeView>>& layers,
                    const std::vector<rm::ArenaResult>& results, const std::vector<rm::RouteChoice>& choices, int ascension,
                    std::size_t rows) {
    RunMap m;
    if (layers.empty() || layers.size() > kMapLayers) return {};
    for (std::size_t l = 0; l < layers.size(); ++l) {
        if (layers[l].empty() || layers[l].size() > kMapWidth) return {};
        MapLayer layer;
        for (std::size_t n = 0; n < layers[l].size(); ++n) {
            const rm::RunMapNodeView& v = layers[l][n];
            MapNode node;
            node.stage = v.map_key >= 0 && v.map_key < kNoStage ? v.map_key : -1;
            node.tier = static_cast<std::uint8_t>(std::clamp(v.tier, 0, 255));
            node.flags = static_cast<std::uint8_t>((v.stop ? kNodeStop : 0) | (v.nightmare ? kNodeNightmare : 0) |
                                                   (!v.cult_name.empty() ? kNodeCult : 0));
            node.look = LookCode(c, v.look);
            if (v.nightmare) node.traits = online_nightmare::TraitMask(v.nightmare_traits);
            for (const int next : v.next) {
                if (next >= 0 && next < static_cast<int>(kMapWidth)) node.next = static_cast<std::uint8_t>(node.next | (1u << next));
            }
            if (v.current) {
                m.here = static_cast<std::uint8_t>(l);
                m.hereNode = static_cast<std::uint8_t>(n);
            }
            layer.nodes.push_back(node);
        }
        // Make's result for the layer: the first with its arena.
        for (const rm::ArenaResult& r : results) {
            if (r.arena != static_cast<int>(l) + 1) continue;
            layer.letter = static_cast<std::uint8_t>(RatingCode(r.rating) | (r.plus ? kPlus : 0));
            for (std::size_t n = 0; n < layers[l].size(); ++n) {
                if (!layers[l][n].arena_name.empty() && layers[l][n].arena_name == r.arena_name) {
                    layer.played = static_cast<std::uint8_t>(n + 1);
                    break;
                }
            }
            layer.stop = StopCode(c, r.stop_id);
            break;
        }
        m.layers.push_back(std::move(layer));
    }
    // The choices are the next layer's nodes after the current one (the first layer's before any).
    const std::size_t at = m.here == kNone ? 0 : static_cast<std::size_t>(m.here) + 1;
    for (std::size_t i = 0; i < choices.size() && i < rows && at < m.layers.size(); ++i) {
        const int node = choices[i].node;
        if (node >= 0 && static_cast<std::size_t>(node) < m.layers[at].nodes.size())
            m.layers[at].nodes[static_cast<std::size_t>(node)].choice = static_cast<std::uint8_t>(i + 1);
    }
    m.ascension = static_cast<std::uint8_t>(std::clamp(ascension, 0, 255));
    if (!ValidMap(m, rows)) return {};
    return m;
}

// The run's summary as EndRun would make it (rm::RunController::EndRun): its results, its time in arenas, its kills and Naira.
inline RunEnd EndOf(const rm::Content& c, const rm::RunState& st, const std::vector<std::vector<rm::RunMapNodeView>>& layers,
                    bool endless, int recipient = 1) {
    if (st.results.size() > kEndArenas) return {};
    const auto u32 = [](double v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0, 4294967295.0)); };
    const auto u16 = [](double v) { return static_cast<std::uint16_t>(std::clamp(v, 0.0, 65535.0)); };
    RunEnd e;
    e.known = true;
    e.flags = static_cast<std::uint8_t>((endless ? kEndEndless : 0) | (st.phase == rm::Phase::RunComplete ? kEndCompleted : 0));
    e.arenaCount = static_cast<std::uint8_t>(std::clamp(st.arena_count, 0, 255));
    e.ascension = static_cast<std::uint8_t>(std::clamp(st.ascension, 0, 255));
    double seconds = 0.0, kills = 0.0;
    for (const rm::ArenaMetrics& a : st.arenas) {
        seconds += std::max(0.0, a.end_time - a.start_time);
        kills += a.player_kills;
    }
    e.seconds = u32(std::round(seconds));
    e.kills = u32(kills);
    const auto purse = [&](int seat) {
        const rm::Purse p = rm::PurseOf(st, seat);
        return EndPurse{static_cast<std::uint64_t>(std::max<std::int64_t>(0, p.earned)), static_cast<std::uint64_t>(std::max<std::int64_t>(0, p.spent)),
                        static_cast<std::uint32_t>(std::clamp<std::int64_t>(p.balance, 0, UINT32_MAX))};
    };
    const EndPurse one = purse(0);
    e.naira = one.earned; e.spent = one.spent; e.nairaLeft = one.left;
    if (st.own_wallets) {
        const EndPurse two = purse(recipient);
        e.flags |= kEndWallets;
        e.wallets = {{one, two}};
        e.naira += two.earned; e.spent += two.spent;
        e.nairaLeft = static_cast<std::uint32_t>(std::min<std::uint64_t>(std::uint64_t{one.left} + two.left, UINT32_MAX));
    }
    for (const rm::ArenaResult& r : st.results) {
        EndArena a;
        const int stage = StageOf(c, layers, r);
        a.stage = stage >= 0 && stage < kNoStage ? stage : -1;
        a.flags = static_cast<std::uint8_t>((r.boss ? kArenaBoss : 0) | (r.no_damage ? kArenaClean : 0) | (r.plus ? kArenaPlus : 0) |
                                            (r.cut ? kArenaCut : 0));
        a.rating = RatingCode(r.rating);
        a.stop = StopCode(c, r.stop_id);
        a.score = u32(static_cast<double>(r.score));
        a.par = u32(static_cast<double>(r.score_par));
        a.seconds = u16(std::round(r.time_seconds));
        a.kills = u16(r.kills);
        e.arenas.push_back(a);
    }
    return e;
}

// Each player's part (2026-12-21, the workshop's L): `session` the host's (SeatBought, SeatCurses).
template <class Session>
inline void AddSeats(RunEnd& e, Session& session, int recipient = 1) {
    if (!e.known) return;
    for (int seat = 0; seat < 2; ++seat) {
        const int owner = seat ? recipient : 0;
        if (session.SeatBought(owner)) e.bought = static_cast<std::uint8_t>(e.bought | (1u << seat));
        e.curses[static_cast<std::size_t>(seat)] = static_cast<std::uint8_t>(std::clamp(session.SeatCurses(owner), 0, 255));
    }
}

// ---- each PC: the wire's as solo's inputs -------------------------------------------------------------------------------
// runmapview::Make's inputs from a sent map: the layers as the host's snapshot had them (named from this PC's content), each
// layer's result as far as Make reads one, and the route choices by the vote's rows.
struct MapInputs {
    std::vector<std::vector<rm::RunMapNodeView>> layers;
    std::vector<rm::ArenaResult> results;
    std::vector<rm::RouteChoice> choices;
};
inline MapInputs InputsOf(const RunMap& m, const rm::Content& c) {
    MapInputs in;
    for (std::size_t l = 0; l < m.layers.size(); ++l) {
        const MapLayer& layer = m.layers[l];
        std::vector<rm::RunMapNodeView> views;
        for (std::size_t n = 0; n < layer.nodes.size(); ++n) {
            const MapNode& node = layer.nodes[n];
            rm::RunMapNodeView v;
            v.map_key = node.stage;
            v.arena_name = ArenaName(c, node.stage);
            v.boss_name = BossName(c, node.stage);
            v.tier = node.tier;
            v.stop = (node.flags & kNodeStop) != 0;
            v.nightmare = (node.flags & kNodeNightmare) != 0;
            if (v.nightmare) v.nightmare_traits = online_nightmare::TraitsOf(node.traits);
            if (node.flags & kNodeCult) v.cult_name = c.economy().project_bingo.cult.name;
            v.look = LookName(c, node.look);
            for (std::size_t i = 0; i < kMapWidth; ++i) {
                if (node.next & (1u << i)) v.next.push_back(static_cast<int>(i));
            }
            v.current = l == m.here && n == m.hereNode;
            if (node.choice) {
                if (in.choices.size() < node.choice) in.choices.resize(node.choice);
                in.choices[node.choice - 1u].node = static_cast<int>(n);
                in.choices[node.choice - 1u].map_key = node.stage;
            }
            views.push_back(std::move(v));
        }
        if (layer.letter) {
            rm::ArenaResult r;
            r.arena = static_cast<int>(l) + 1;
            r.rating = static_cast<rm::Rating>((layer.letter & 0x0F) - 1);
            r.plus = (layer.letter & kPlus) != 0;
            if (layer.played) r.arena_name = views[layer.played - 1u].arena_name;
            if (const rm::StopDef* stop = StopOf(c, layer.stop)) {
                r.stop_id = stop->id;
                r.stop_title = stop->title;
            }
            in.results.push_back(std::move(r));
        }
        in.layers.push_back(std::move(views));
    }
    return in;  // a row with no node of its own keeps RouteChoice's node -1
}

// runend::Build's summary from a sent run's end: the run's results and totals; the Credits, unlocks, daily and record are
// this PC's own (its banking, BankOnlineEarnings), added by the caller. `names`: each arena's map name as shown. `seat`: this
// PC's player, whose own Naira it says (-1: the team's).
inline rm::RunSummary SummaryOf(const RunEnd& e, const rm::Content& c, std::vector<std::string>* names = nullptr, int seat = -1) {
    rm::RunSummary s;
    s.completed = (e.flags & kEndCompleted) != 0;
    s.end_reason = s.completed ? "complete" : "died";
    s.endless = (e.flags & kEndEndless) != 0;
    s.arena_count = e.arenaCount;
    s.arenas_cleared = static_cast<int>(e.arenas.size());
    s.time_seconds = e.seconds;
    s.total_kills = e.kills;
    const EndPurse purse = e.PurseOf(seat);
    s.supplies_earned = static_cast<std::int64_t>(std::min<std::uint64_t>(purse.earned, INT64_MAX));
    s.supplies_spent = static_cast<std::int64_t>(std::min<std::uint64_t>(purse.spent, INT64_MAX));
    s.ascension = e.ascension;
    for (std::size_t i = 0; i < e.arenas.size(); ++i) {
        const EndArena& a = e.arenas[i];
        rm::ArenaResult r;
        r.arena = static_cast<int>(i) + 1;
        r.arena_name = ArenaName(c, a.stage);
        r.boss = (a.flags & kArenaBoss) != 0;
        r.no_damage = (a.flags & kArenaClean) != 0;
        r.plus = (a.flags & kArenaPlus) != 0;
        r.cut = (a.flags & kArenaCut) != 0;
        r.rating = static_cast<rm::Rating>(std::clamp<int>(a.rating, 1, 4) - 1);
        if (const rm::StopDef* stop = StopOf(c, a.stop)) {
            r.stop_id = stop->id;
            r.stop_title = stop->title;
        }
        r.score = a.score;
        r.score_par = a.par;
        r.time_seconds = a.seconds;
        r.kills = a.kills;
        s.run_score += r.score;
        if (names) names->push_back(r.arena_name);
        s.arenas.push_back(std::move(r));
    }
    return s;
}

// The host's run (SummaryOf) with this PC's own banking (BankOnlineEarnings' summary): its Credits, what it opened, its
// record before the run and its co-op daily. None (a START AT run banks nothing): no Credits.
inline rm::RunSummary WithBank(rm::RunSummary s, const rm::RunSummary* bank) {
    if (bank == nullptr) return s;
    s.run_id = bank->run_id;
    s.character_id = bank->character_id;
    s.credits_pending = bank->credits_pending;
    s.credits_banked = bank->credits_banked;
    s.already_banked = bank->already_banked;
    s.previous_best_arena = bank->previous_best_arena;
    s.unlocked = bank->unlocked;
    s.ladder_unlocks = bank->ladder_unlocks;
    s.ascension_opened = bank->ascension_opened;
    s.daily_date = bank->daily_date;
    s.daily_score = bank->daily_score;
    s.daily_day_best_before = bank->daily_day_best_before;
    s.daily_best_before = bank->daily_best_before;
    // Its record for the boards (2026-12-21, the workshop's L): the run's end's place and chip read them.
    s.receipt = bank->receipt;
    s.receipt_refusal = bank->receipt_refusal;
    s.receipt_queued = bank->receipt_queued;
    return s;
}

}  // namespace rmre5::online_screens
