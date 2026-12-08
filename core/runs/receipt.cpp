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
    r.players = std::clamp(players, 1, 2);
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
    return r;
}

std::int64_t ArenasTotal(const RunReceipt& r) {
    std::int64_t total = 0;
    for (const ReceiptArena& a : r.arenas) total += a.score;
    return total;
}

std::string ReceiptRefusal(const RunReceipt& r) {
    if (r.unlocked) return "unlocked";
    if (r.developer) return "developer";
    if (r.mod_version.empty()) return "version";
    if (r.board != "daily" && r.board != "style" && r.board != "runs") return "board";
    if (r.total < 0 || r.total != ArenasTotal(r)) return "total";
    return {};
}

std::string SerializeReceipt(const RunReceipt& r) {
    json arenas = json::array();
    for (const ReceiptArena& a : r.arenas) {
        arenas.push_back({{"n", a.number}, {"map", a.map}, {"boss", a.boss}, {"seconds", a.seconds}, {"kills", a.kills},
                          {"hits", a.hits}, {"score", a.score}, {"cleared", a.cleared}});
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
                    {"developer", r.developer}};
    return j.dump();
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
        r.arenas.push_back(std::move(arena));
    }
    return r;
}

}  // namespace rm
