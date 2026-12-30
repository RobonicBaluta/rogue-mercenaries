// A finished run's record for the online leaderboards (rm/receipt.h).
#include "rm/receipt.h"

#include <algorithm>
#include <type_traits>

#include <nlohmann/json.hpp>

#include "rm/run_state.h"

namespace rm {

using json = nlohmann::json;

std::string ReceiptBoard(const RunSummary& s) {
    if (!s.daily_date.empty()) return "daily";
    if (s.style) return "style";
    return "runs";
}

RunReceipt MakeReceipt(const RunSummary& s, const ReceiptContext& context, int players, bool online, bool developer) {
    RunReceipt r;
    r.board = ReceiptBoard(s);
    r.day = s.daily_date;
    r.run_id = s.run_id;
    r.seed = s.seed;
    r.character_id = s.character_id;
    r.skin_id = s.skin_id;
    r.length_id = s.length_id;
    r.players = std::clamp(players, 1, online ? 4 : 2);
    r.online = online;
    r.endless = s.endless;
    r.ascension = std::max(0, s.ascension);
    for (const auto& [id, stacks] : s.perks) {
        if (stacks > 0) r.perks.push_back(id);
    }
    std::sort(r.perks.begin(), r.perks.end());
    int number = 0;
    for (const ArenaResult& a : s.arenas) {
        ReceiptArena arena;
        arena.number = ++number;
        arena.map = a.arena_name;
        arena.boss = a.boss;
        arena.seconds = a.time_seconds;
        arena.kills = a.kills;
        arena.hits = a.hits;
        arena.score = a.score;
        arena.redo = a.redone;
        arena.nightmare = !a.nightmare.empty();
        r.arenas.push_back(std::move(arena));
    }
    if (s.unfinished) {
        ReceiptArena arena;
        arena.number = ++number;
        arena.map = s.final_arena;
        arena.seconds = s.unfinished_seconds;
        arena.kills = s.unfinished_kills;
        arena.score = s.unfinished_points;
        arena.cleared = false;
        arena.redo = s.unfinished_redone;
        r.arenas.push_back(std::move(arena));
    }
    r.total = s.run_score;
    r.arenas_cleared = s.arenas_cleared;
    r.arena_count = s.arena_count;
    r.seconds = s.time_seconds;
    r.kills = s.total_kills;
    r.completed = s.completed;
    r.end_reason = s.end_reason;
    r.mod_version = context.mod_version;
    r.unlocked = context.unlocked;
    r.developer = developer;
    r.redos = std::max(0, s.redos);
    r.save_mismatch = s.save_mismatch;
    r.rules_changed = s.rules_changed;
    r.marks = s.marks;
    r.enhanced_movement = s.enhanced_movement;
    r.unranked = s.unranked;
    return r;
}

namespace {
// A leaderboards player id: a lowercase UUID (8-4-4-4-12 hex digits).
bool PartnerId(std::string_view s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}
}  // namespace

RunReceipt MakeOnlineReceipt(const RunSummary& s, const ReceiptContext& context, bool developer, bool host, std::string_view partner, int players, int seat) {
    RunReceipt r = MakeReceipt(s, context, players, true, developer);
    if (players > 2) {
        r.group_seat = seat;
        return r;
    }
    // A co-op daily ranks with the other two-player runs: the daily board is one player's a day. Its day goes with it, for
    // DAILY FOR TWO's own board (2026-12-24).
    if (r.board == "daily") {
        r.coop_day = r.day;
        r.board = "runs";
        r.day.clear();
    }
    r.pair_host = host;
    if (PartnerId(partner)) r.partner = std::string(partner);
    return r;
}

std::int64_t ArenasTotal(const RunReceipt& r) {
    std::int64_t total = 0;
    for (const ReceiptArena& a : r.arenas) total += a.score;
    return total;
}

std::string ReceiptRefusal(const RunReceipt& r) {
    if (r.unranked) return "unranked";  // the player's own pick (UNRANKED, 2026-12-24): first, it is what the end screen says
    if (r.unlocked) return "unlocked";
    if (r.developer) return "developer";
    if (r.mod_version.empty()) return "version";
    if (r.board != "daily" && r.board != "style" && r.board != "runs") return "board";
    if (r.total < 0 || r.total != ArenasTotal(r)) return "total";
    if (r.save_mismatch) return "save";
    if (r.rules_changed) return "rules";
    if (r.players > 2 && (!r.online || r.players > 4 || r.board != "runs" || r.group_seat < 0 ||
        r.group_seat >= r.players || r.pair_host || !r.partner.empty())) return "group";
    if (!r.online && (r.pair_host || !r.partner.empty())) return "pair";  // a pair is an online run's
    if (!r.coop_day.empty() && (!r.online || r.players != 2 || r.board != "runs")) return "pair";  // a co-op daily is too
    return {};
}

std::string SerializeReceipt(const RunReceipt& r) {
    json arenas = json::array();
    for (const ReceiptArena& a : r.arenas) {
        json arena = {{"n", a.number}, {"map", a.map}, {"boss", a.boss}, {"seconds", a.seconds}, {"kills", a.kills},
                      {"hits", a.hits}, {"score", a.score}, {"cleared", a.cleared}};
        if (a.redo) arena["redo"] = true;  // only on the arenas played again: a record keeps its size
        if (a.nightmare) arena["nightmare"] = true;  // only on a Nightmare boss's arena
        arenas.push_back(std::move(arena));
    }
    const json j = {{"schema", r.schema},
                    {"board", r.board},
                    {"day", r.day},
                    {"run", r.run_id},
                    {"seed", std::to_string(r.seed)},  // as text: a JSON number can't hold all 64 bits everywhere
                    {"character", r.character_id},
                    {"skin", r.skin_id},
                    {"length", r.length_id},
                    {"players", r.players},
                    {"online", r.online},
                    {"endless", r.endless},
                    {"ascension", r.ascension},
                    {"perks", r.perks},
                    {"arenas", std::move(arenas)},
                    {"total", r.total},
                    {"arenas_cleared", r.arenas_cleared},
                    {"arena_count", r.arena_count},
                    {"seconds", r.seconds},
                    {"kills", r.kills},
                    {"completed", r.completed},
                    {"end_reason", r.end_reason},
                    {"version", r.mod_version},
                    {"unlocked", r.unlocked},
                    {"developer", r.developer},
                    {"redos", r.redos},
                    {"save_mismatch", r.save_mismatch},
                    {"rules_changed", r.rules_changed},
                    {"marks", r.marks},
                    {"enhanced_movement", r.enhanced_movement}};
    if (!r.online) return j.dump();
    json online = j;  // an online run's pair (2026-12-21)
    if (r.players > 2) online["group_seat"] = r.group_seat;
    else online["pair"] = {{"host", r.pair_host}, {"partner", r.partner}};
    if (!r.coop_day.empty()) online["coop_day"] = r.coop_day;  // DAILY FOR TWO's day (2026-12-24)
    return online.dump();
}

std::optional<RunReceipt> ParseReceipt(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object()) return std::nullopt;
    const auto str = [&](const json& o, const char* key, std::string& out) {
        const auto it = o.find(key);
        if (it == o.end() || !it->is_string()) return false;
        out = it->get<std::string>();
        return true;
    };
    const auto num = [&](const json& o, const char* key, auto& out) {
        const auto it = o.find(key);
        if (it == o.end() || !it->is_number()) return false;
        out = it->get<std::remove_reference_t<decltype(out)>>();
        return true;
    };
    const auto flag = [&](const json& o, const char* key, bool& out) {
        const auto it = o.find(key);
        if (it == o.end() || !it->is_boolean()) return false;
        out = it->get<bool>();
        return true;
    };
    RunReceipt r;
    std::string seed;
    if (!num(j, "schema", r.schema) || r.schema != 1) return std::nullopt;
    if (!str(j, "board", r.board) || !str(j, "day", r.day) || !str(j, "run", r.run_id) || !str(j, "seed", seed) ||
        !str(j, "character", r.character_id) || !str(j, "skin", r.skin_id) || !str(j, "length", r.length_id) ||
        !num(j, "players", r.players) || !flag(j, "online", r.online) || !flag(j, "endless", r.endless) ||
        !num(j, "total", r.total) || !num(j, "arenas_cleared", r.arenas_cleared) || !num(j, "arena_count", r.arena_count) ||
        !num(j, "seconds", r.seconds) || !num(j, "kills", r.kills) || !flag(j, "completed", r.completed) ||
        !str(j, "end_reason", r.end_reason) || !str(j, "version", r.mod_version) || !flag(j, "unlocked", r.unlocked) ||
        !flag(j, "developer", r.developer)) {
        return std::nullopt;
    }
    // The Cheaters workshop's (2026-12-17): a record from before them has none.
    if (const auto it = j.find("redos"); it != j.end()) {
        if (!it->is_number_integer() || it->get<std::int64_t>() < 0 || it->get<std::int64_t>() > 100000) return std::nullopt;
        r.redos = static_cast<int>(it->get<std::int64_t>());
    }
    if (j.contains("save_mismatch") && !flag(j, "save_mismatch", r.save_mismatch)) return std::nullopt;
    if (j.contains("rules_changed") && !flag(j, "rules_changed", r.rules_changed)) return std::nullopt;
    if (j.contains("enhanced_movement") && !flag(j, "enhanced_movement", r.enhanced_movement)) return std::nullopt;
    if (const auto it = j.find("marks"); it != j.end()) {
        if (!it->is_object()) return std::nullopt;
        for (const auto& [kind, n] : it->items()) {
            if (!n.is_number_integer() || n.get<std::int64_t>() < 0 || n.get<std::int64_t>() > 1000000) return std::nullopt;
            r.marks[kind] = static_cast<int>(n.get<std::int64_t>());
        }
    }
    // An online run's pair (2026-12-21): only in an online record, its partner a leaderboards id or "".
    if (r.players > 2) {
        if (!r.online || r.players > 4 || j.contains("pair") || r.board!="runs" || !num(j,"group_seat",r.group_seat) ||
            r.group_seat < 0 || r.group_seat >= r.players) return std::nullopt;
    } else if (j.contains("group_seat")) return std::nullopt;
    if (const auto it = j.find("pair"); it != j.end()) {
        if (!r.online || !it->is_object() || !flag(*it, "host", r.pair_host) || !str(*it, "partner", r.partner) ||
            (!r.partner.empty() && !PartnerId(r.partner)))
            return std::nullopt;
    }
    // DAILY FOR TWO's day (2026-12-24): only in an online record, a date.
    if (const auto it = j.find("coop_day"); it != j.end()) {
        if (!r.online || !it->is_string() || it->get<std::string>().size() != 10) return std::nullopt;
        r.coop_day = it->get<std::string>();
    }
    // Its Ascension level: a record from before 0.3.7 has none (level 0).
    if (const auto asc = j.find("ascension"); asc != j.end()) {
        if (!asc->is_number_integer() || asc->get<std::int64_t>() < 0 || asc->get<std::int64_t>() > 1000) return std::nullopt;
        r.ascension = static_cast<int>(asc->get<std::int64_t>());
    }
    try {
        std::size_t used = 0;
        r.seed = std::stoull(seed, &used);
        if (used != seed.size()) return std::nullopt;
    } catch (...) {
        return std::nullopt;
    }
    const auto perks = j.find("perks");
    const auto arenas = j.find("arenas");
    if (perks == j.end() || !perks->is_array() || arenas == j.end() || !arenas->is_array()) return std::nullopt;
    for (const json& p : *perks) {
        if (!p.is_string()) return std::nullopt;
        r.perks.push_back(p.get<std::string>());
    }
    for (const json& a : *arenas) {
        if (!a.is_object()) return std::nullopt;
        ReceiptArena arena;
        if (!num(a, "n", arena.number) || !str(a, "map", arena.map) || !flag(a, "boss", arena.boss) ||
            !num(a, "seconds", arena.seconds) || !num(a, "kills", arena.kills) || !num(a, "hits", arena.hits) ||
            !num(a, "score", arena.score) || !flag(a, "cleared", arena.cleared)) {
            return std::nullopt;
        }
        if (a.contains("redo") && !flag(a, "redo", arena.redo)) return std::nullopt;
        if (a.contains("nightmare") && !flag(a, "nightmare", arena.nightmare)) return std::nullopt;
        r.arenas.push_back(std::move(arena));
    }
    return r;
}

}  // namespace rm
