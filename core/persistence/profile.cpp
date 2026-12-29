#include "rm/profile.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <limits>
#include <mutex>
#include <sstream>
#include <system_error>
#include <thread>

#include <nlohmann/json.hpp>

#include "rm/daily.h"
#include "rm/events.h"
#include "rm/rng.h"

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#include "rm/common.h"
#endif

namespace rm {
namespace {

using nlohmann::json;
namespace fs = std::filesystem;

constexpr std::string_view kBankPrefix = "bank:";
constexpr std::string_view kChecksumPrefix = "fnv1a64:";

std::string Hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
    return buf;
}

std::string Checksum(const json& body) { return std::string(kChecksumPrefix) + Hex64(Fnv1a64(body.dump())); }

json SetToJson(const StringSet& s) {
    json arr = json::array();
    for (const std::string& v : s) arr.push_back(v);
    return arr;
}

json DailyToJson(const DailyRecord& r) {
    json j = {{"date", r.date},
            {"character", r.character_id},
            {"skin", r.skin_id},
            {"length", r.length_id},
            {"score", r.score},
            {"arenas_cleared", r.arenas_cleared},
            {"arena_count", r.arena_count},
            {"completed", r.completed},
            {"finished", r.finished},
            {"attempts", r.attempts}};
    if (r.open) j["open"] = true;
    if (r.unranked) j["unranked"] = true;  // UNRANKED (2026-12-24); absent in older saves
    return j;
}

// A daily record as DailyToJson writes it; false (and `err`) when it is not one.
bool DailyFromJson(const json& j, DailyRecord& r, std::string& err) {
    const auto text = [&](const char* key, std::string& out) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_string()) return false;
        out = it->get<std::string>();
        return true;
    };
    const auto number = [&](const char* key, std::int64_t& out) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_number_integer() || it->get<std::int64_t>() < 0) return false;
        out = it->get<std::int64_t>();
        return true;
    };
    const auto flag = [&](const char* key, bool& out) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_boolean()) return false;
        out = it->get<bool>();
        return true;
    };
    std::int64_t cleared = 0, count = 0, attempts = 0;
    if (!j.is_object() || !text("date", r.date) || r.date.empty() || !text("character", r.character_id) ||
        !text("skin", r.skin_id) || !text("length", r.length_id) || !number("score", r.score) ||
        !number("arenas_cleared", cleared) || !number("arena_count", count) || !flag("completed", r.completed) ||
        !flag("finished", r.finished) || !number("attempts", attempts) || cleared > 1000 || count > 1000 ||
        attempts > 1000000) {
        err = "invalid daily run record";
        return false;
    }
    r.arenas_cleared = static_cast<int>(cleared);
    r.arena_count = static_cast<int>(count);
    r.attempts = static_cast<int>(attempts);
    (void)flag("open", r.open);  // written while a co-op daily's first arena runs
    (void)flag("unranked", r.unranked);
    return true;
}

// The best style run (rm/style.h) as the profile writes it.
json StyleToJson(const StyleRecord& r) {
    return {{"character", r.character_id}, {"skin", r.skin_id}, {"points", r.points}, {"marks", r.marks},
            {"stages_cleared", r.stages_cleared}, {"stage_count", r.stage_count}, {"completed", r.completed}};
}

// A style record as StyleToJson writes it; false (and `err`) when it is not one.
bool StyleFromJson(const json& j, StyleRecord& r, std::string& err) {
    const auto number = [&](const char* key, std::int64_t& out, std::int64_t most) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_number_integer() || it->get<std::int64_t>() < 0 || it->get<std::int64_t>() > most) return false;
        out = it->get<std::int64_t>();
        return true;
    };
    std::int64_t marks = 0, cleared = 0, count = 0;
    const auto character = j.is_object() ? j.find("character") : j.end();
    const auto skin = j.is_object() ? j.find("skin") : j.end();
    const auto completed = j.is_object() ? j.find("completed") : j.end();
    if (!j.is_object() || character == j.end() || !character->is_string() || skin == j.end() || !skin->is_string() ||
        completed == j.end() || !completed->is_boolean() || !number("points", r.points, std::numeric_limits<std::int64_t>::max()) ||
        !number("marks", marks, 5) || !number("stages_cleared", cleared, 1000) || !number("stage_count", count, 1000)) {
        err = "invalid style run record";
        return false;
    }
    r.character_id = character->get<std::string>();
    r.skin_id = skin->get<std::string>();
    r.completed = completed->get<bool>();
    r.marks = static_cast<int>(marks);
    r.stages_cleared = static_cast<int>(cleared);
    r.stage_count = static_cast<int>(count);
    return true;
}

json Body(const Profile& p) {
    json j;
    j["schema_version"] = kProfileSchemaVersion;
    j["credits"] = p.credits.balance();
    json ledger = json::object();
    for (const auto& [id, delta] : p.credits.transactions()) ledger[id] = delta;
    j["ledger"] = std::move(ledger);
    j["unlocked_characters"] = SetToJson(p.unlocked_characters);
    j["unlocked_perks"] = SetToJson(p.unlocked_perks);
    j["unlocked_weapons"] = SetToJson(p.unlocked_weapons);
    j["unlocked_albums"] = SetToJson(p.unlocked_albums);
    j["unlocked_voices"] = SetToJson(p.unlocked_voices);
    {
        json equipped = json::object();
        for (const auto& [character, perks] : p.equipped_perks) {
            if (!perks.empty()) equipped[character] = perks;
        }
        j["equipped_perks"] = std::move(equipped);
    }
    if (!p.random_left_out.empty() || !p.random_last.empty()) {  // RANDOM (rm/random_pick.h)
        json random = json::object();
        if (!p.random_left_out.empty()) random["left_out"] = SetToJson(p.random_left_out);
        if (!p.random_last.empty()) random["last"] = p.random_last;
        j["random"] = std::move(random);
    }
    j["cosmetics"] = SetToJson(p.cosmetics);
    j["emotes"] = SetToJson(p.emotes);
    j["stats"] = {
        {"runs_started", p.stats.runs_started},
        {"runs_completed", p.stats.runs_completed},
        {"runs_failed", p.stats.runs_failed},
        {"best_arena", p.stats.best_arena},
        {"total_kills", p.stats.total_kills},
        {"credits_earned", p.stats.credits_earned},
        {"no_damage_arenas", p.stats.no_damage_arenas},
        {"s_rank_arenas", p.stats.s_rank_arenas},
    };
    json by_character = json::object();
    for (const auto& [id, n] : p.stats.runs_completed_as) by_character[id] = n;
    j["stats"]["runs_completed_as"] = std::move(by_character);
    j["stats"]["bosses_beaten"] = SetToJson(p.stats.bosses_beaten);
    j["stats"]["met_enemies"] = SetToJson(p.stats.met_enemies);
    j["stats"]["maps_fought"] = SetToJson(p.stats.maps_fought);
    j["stats"]["maps_won"] = SetToJson(p.stats.maps_won);
    j["stats"]["last_run_maps"] = p.stats.last_run_maps;
    j["next_run_number"] = p.next_run_number;
    if (!p.seal_id.empty()) j["seal"] = {{"id", p.seal_id}, {"serial", p.seal_serial}};
    if (p.active_run) {
        const ActiveRunCheckpoint& a = *p.active_run;
        j["active_run"] = {
            {"run_id", a.run_id},
            {"character_id", a.character_id},
            {"seed", a.seed},
            {"arenas_cleared", a.arenas_cleared},
            {"kills", a.kills},
            {"credits_pending", a.credits_pending},
        };
        // The resume point as nested objects (readable in the file); text that is no JSON object
        // is dropped (the run is then only settled, as before).
        for (const auto& [key, text] : {std::pair<const char*, const std::string*>{"resume", &a.resume},
                                        std::pair<const char*, const std::string*>{"resume_adapter", &a.resume_adapter},
                                        std::pair<const char*, const std::string*>{"fight_adapter", &a.fight_adapter}}) {
            if (text->empty()) continue;
            json parsed = json::parse(*text, nullptr, false);
            if (parsed.is_object()) j["active_run"][key] = std::move(parsed);
        }
        // The fight under way and what is known of it (the Cheaters workshop): only when there is one.
        if (a.fight_arena > 0) j["active_run"]["fight_arena"] = a.fight_arena;
        if (a.fight_crashed) j["active_run"]["fight_crashed"] = true;
        if (a.fight_left) j["active_run"]["fight_left"] = true;
        if (!a.fight_marks.empty()) j["active_run"]["fight_marks"] = a.fight_marks;
        if (a.save_mismatch) j["active_run"]["save_mismatch"] = true;
    } else {
        j["active_run"] = nullptr;
    }
    if (p.online_run) {
        const auto& cp = *p.online_run;
        json rows = json::array();
        for (const auto& arena : cp.arenas) {
            if (arena.stop) {  // a fight-less "?" stop (2026-12-21): a zero C clear to older builds
                rows.push_back(json{{"target", 1}, {"kills", 0}, {"credits", 0}, {"rating", "C"}, {"no_damage", false}, {"stop", true}});
                continue;
            }
            json row = {{"target", arena.target}, {"kills", arena.kills}, {"credits", arena.credits},
                        {"rating", arena.rating ? std::string(RatingName(*arena.rating)) : ""}, {"no_damage", arena.no_damage}};
            if (arena.boss >= 0) row["boss"] = arena.boss;  // real bosses online (2026-12-09)
            if (arena.nightmare) row["nightmare"] = true;  // NIGHTMARE online (2026-12-23); absent in older saves
            if (arena.both_climbed) row["both_climbed"] = true;  // GIANT SLAYERS (2026-12-25); absent in older saves
            if (arena.cult) row["cult"] = true;  // MISSIONARIES (2026-12-25); absent in older saves
            if (arena.cut) row["cut"] = true;  // END THIS ARENA online (2026-12-09); absent in older saves
            if (arena.plus) row["plus"] = true;  // achievements (2026-12-10); absent in older saves
            if (arena.own_kills >= 0) row["own_kills"] = arena.own_kills;
            if (arena.stop_credits > 0) row["stop_credits"] = arena.stop_credits;  // a "?" stop's Credits (2026-12-20)
            if (arena.score > 0) row["score"] = arena.score;  // DAILY FOR TWO's arena score (2026-12-20)
            if (arena.kinds) {  // this player's kills by kind and a hit taken (2026-12-21); absent in older saves
                row["kinds"] = {{"headshots", arena.own_headshots}, {"melee", arena.own_melee}, {"explosive", arena.own_explosive},
                                {"handgun", arena.own_handgun}, {"other", arena.own_other}, {"hit", arena.own_hit}};
            }
            // The arena's row on the boards (2026-12-21): its map, time and hits; absent in older saves.
            if (arena.stage >= 0) row["stage"] = arena.stage;
            if (arena.seconds > 0.0) row["seconds"] = arena.seconds;
            if (arena.hits > 0) row["hits"] = arena.hits;
            rows.push_back(std::move(row));
        }
        j["online_run"] = {{"first_epoch", cp.first_epoch}, {"character", cp.character_id}, {"arenas", std::move(rows)}};
        if (cp.ascension > 0) j["online_run"]["ascension"] = cp.ascension;
        if (cp.ach_counted > 0) j["online_run"]["ach_counted"] = cp.ach_counted;
        if (cp.stops_counted > 0) j["online_run"]["stops_counted"] = cp.stops_counted;  // Wanderer online (2026-12-28)
        if (cp.nightmares) j["online_run"]["nightmares"] = true;  // NIGHTMARE online (2026-12-23); absent in older saves
        if (cp.enhanced_movement) j["online_run"]["enhanced_movement"] = true;  // Enhanced Movement in runs (2026-12-23)
        if (cp.unranked) j["online_run"]["unranked"] = true;  // UNRANKED (2026-12-24); absent in older saves
        if (!cp.daily_date.empty()) j["online_run"]["daily"] = cp.daily_date;  // DAILY FOR TWO (2026-12-20)
        if (!cp.own.empty()) {
            j["online_run"]["continue"] = {{"host", cp.host}, {"partner", cp.partner}, {"resume", cp.resume}, {"own", cp.own}};
            if (!cp.previous_own.empty()) j["online_run"]["continue"]["previous_own"] = cp.previous_own;
            if (!cp.fight.empty()) j["online_run"]["continue"]["fight"] = cp.fight;  // card E (2026-12-22)
        }
    }
    // The daily runs (rm/daily.h), written once one was played.
    if (!p.daily.empty() || p.daily_best) {
        json days = json::array();
        for (const DailyRecord& r : p.daily) days.push_back(DailyToJson(r));
        j["daily"] = {{"days", std::move(days)}};
        if (p.daily_best) j["daily"]["best"] = DailyToJson(*p.daily_best);
    }
    // DAILY FOR TWO's co-op daily runs (2026-12-20), written once one was played.
    if (!p.coop_daily.empty() || p.coop_daily_best) {
        json days = json::array();
        for (const DailyRecord& r : p.coop_daily) days.push_back(DailyToJson(r));
        j["coop_daily"] = {{"days", std::move(days)}};
        if (p.coop_daily_best) j["coop_daily"]["best"] = DailyToJson(*p.coop_daily_best);
    }
    // The style runs (rm/style.h), written once one ended.
    if (p.style_runs > 0 || p.style_best) {
        j["style"] = {{"runs", p.style_runs}};
        if (p.style_best) j["style"]["best"] = StyleToJson(*p.style_best);
    }
    // The online leaderboards' outbox (rm/receipt.h), written while it holds a record.
    if (!p.leaderboard_outbox.empty()) j["leaderboard"] = {{"outbox", p.leaderboard_outbox}};
    // RANKING's last pick (UNRANKED, 2026-12-24), written only when UNRANKED.
    if (p.unranked_pick) j["unranked"] = true;
    // Ascension (rm/ascension.h), written once a level is open or picked.
    if (p.ascension.open > 0 || p.ascension.pick >= 0 || !p.ascension.won.empty() || !p.ascension.kept_curse.empty()) {
        json won = json::object();
        for (const auto& [id, level] : p.ascension.won) won[id] = level;
        j["ascension"] = {{"open", p.ascension.open}, {"pick", p.ascension.pick}, {"won", std::move(won)}};
        if (!p.ascension.kept_curse.empty()) j["ascension"]["kept_curse"] = p.ascension.kept_curse;
    }
    // Achievements (rm/achievements.h), written once anything is counted, earned, pinned or worn.
    if (const AchievementsRecord& a = p.achievements; a != AchievementsRecord{}) {
        json counters = json::object();
        for (const auto& [id, n] : a.counters) counters[id] = n;
        json earned = json::object();
        for (const auto& [id, mark] : a.earned) {
            json m = {{"tier", mark.tier}};
            if (!mark.at.empty()) m["at"] = mark.at;
            if (mark.times > 0) m["times"] = mark.times;
            earned[id] = std::move(m);
        }
        j["achievements"] = {{"counters", std::move(counters)}, {"earned", std::move(earned)}, {"unseen", SetToJson(a.unseen)},
                             {"pins", a.pins}, {"title", a.title}, {"badge", a.badge}, {"welcomed", a.welcomed},
                             {"welcome_count", a.welcome_count}};
        if (!a.plate.empty()) j["achievements"]["plate"] = a.plate;
        if (!a.colour.empty()) j["achievements"]["colour"] = a.colour;
        if (!a.looks_seen.empty()) j["achievements"]["looks_seen"] = SetToJson(a.looks_seen);
    }
    // The Credits crates (rm/crates.h), written once one was opened or anything is owned or waits.
    if (const CratesRecord& c = p.crates; c != CratesRecord{}) {
        json drops = json::array();
        for (const CrateDrop& d : c.drops) {
            json row = {{"serial", d.serial}, {"crate", d.crate}, {"gun", d.gun}, {"finish", d.finish}, {"pattern", d.pattern}, {"wear", d.wear}};
            if (!d.at.empty()) row["at"] = d.at;
            drops.push_back(std::move(row));
        }
        json worn = json::object();
        for (const auto& [gun, serial] : c.worn) worn[gun] = serial;
        json out = {{"drops", std::move(drops)}, {"next_serial", c.next_serial}, {"opened", c.opened}, {"looks", SetToJson(c.looks)},
                    {"worn", std::move(worn)}, {"poses", SetToJson(c.poses)}, {"free", c.free}, {"free_given", SetToJson(c.free_given)},
                    {"unseen", SetToJson(c.unseen)}};
        if (!c.plate.empty()) out["plate"] = c.plate;
        if (!c.title.empty()) out["title"] = c.title;
        if (!c.badge.empty()) out["badge"] = c.badge;
        if (!c.colour.empty()) out["colour"] = c.colour;
        if (!c.pose.empty()) out["pose"] = c.pose;
        out["taunts"] = json::array({c.taunts[0], c.taunts[1], c.taunts[2], c.taunts[3]});
        j["crates"] = std::move(out);
    }
    return j;
}

/// Validation helpers: each returns false and fills `err` on failure.
bool NonNegInt(const json& obj, const char* key, std::int64_t& out, std::string& err, bool required = true) {
    const auto it = obj.find(key);
    if (it == obj.end()) {
        if (required) err = std::string("missing field '") + key + "'";
        return !required;
    }
    if (!it->is_number_integer()) {
        err = std::string("field '") + key + "' must be an integer";
        return false;
    }
    out = it->get<std::int64_t>();
    if (out < 0) {
        err = std::string("field '") + key + "' must be >= 0";
        return false;
    }
    return true;
}

bool StringSetField(const json& obj, const char* key, StringSet& out, std::string& err, bool required = true) {
    const auto it = obj.find(key);
    if (it == obj.end()) {
        if (required) err = std::string("missing field '") + key + "'";
        return !required;
    }
    if (!it->is_array()) {
        err = std::string("field '") + key + "' must be an array";
        return false;
    }
    out.clear();
    for (const json& v : *it) {
        if (!v.is_string()) {
            err = std::string("field '") + key + "' must contain only strings";
            return false;
        }
        out.insert(v.get<std::string>());
    }
    return true;
}

Result<ParsedProfile> ParseV1(const json& doc) {
    std::string err;
    const auto fail = [&err]() {
        return Result<ParsedProfile>(Status::Error(ErrorCode::ParseError, "schema validation failed: " + err));
    };
    const auto cs = doc.find("checksum");
    if (cs == doc.end() || !cs->is_string()) {
        err = "missing checksum";
        return fail();
    }
    json body = doc;
    body.erase("checksum");
    if (cs->get<std::string>() != Checksum(body)) {
        return Status::Error(ErrorCode::ParseError, "checksum mismatch");
    }

    ParsedProfile out;
    Profile& p = out.profile;
    std::int64_t credits = 0;
    if (!NonNegInt(doc, "credits", credits, err)) return fail();
    const auto ledger = doc.find("ledger");
    if (ledger == doc.end() || !ledger->is_object()) {
        err = "field 'ledger' must be an object";
        return fail();
    }
    StringMap<std::int64_t> txs;
    for (const auto& item : ledger->items()) {
        if (!item.value().is_number_integer()) {
            err = "ledger entries must be integers";
            return fail();
        }
        txs.emplace(item.key(), item.value().get<std::int64_t>());
    }
    p.credits = Ledger::Restore(credits, std::move(txs));
    if (!StringSetField(doc, "unlocked_characters", p.unlocked_characters, err) ||
        !StringSetField(doc, "unlocked_perks", p.unlocked_perks, err) ||
        !StringSetField(doc, "unlocked_weapons", p.unlocked_weapons, err) ||
        !StringSetField(doc, "unlocked_albums", p.unlocked_albums, err, false) ||
        !StringSetField(doc, "unlocked_voices", p.unlocked_voices, err, false) ||
        !StringSetField(doc, "cosmetics", p.cosmetics, err, false) ||
        !StringSetField(doc, "emotes", p.emotes, err, false)) {
        return fail();
    }
    if (const auto eq = doc.find("equipped_perks"); eq != doc.end()) {
        if (!eq->is_object()) {
            err = "field 'equipped_perks' must be an object";
            return fail();
        }
        for (const auto& [character, list] : eq->items()) {
            if (!list.is_array()) {
                err = "field 'equipped_perks." + character + "' must be an array";
                return fail();
            }
            std::vector<std::string> perks;
            for (const json& v : list) {
                if (!v.is_string()) {
                    err = "field 'equipped_perks." + character + "' must contain only strings";
                    return fail();
                }
                perks.push_back(v.get<std::string>());
            }
            if (!perks.empty()) p.equipped_perks[character] = std::move(perks);
        }
    }
    if (const auto random = doc.find("random"); random != doc.end()) {
        if (!random->is_object()) {
            err = "field 'random' must be an object";
            return fail();
        }
        if (!StringSetField(*random, "left_out", p.random_left_out, err, false)) return fail();
        if (const auto last = random->find("last"); last != random->end()) {
            if (!last->is_string()) {
                err = "field 'random.last' must be a string";
                return fail();
            }
            p.random_last = last->get<std::string>();
        }
    }
    const auto stats = doc.find("stats");
    if (stats == doc.end() || !stats->is_object()) {
        err = "field 'stats' must be an object";
        return fail();
    }
    if (!NonNegInt(*stats, "runs_started", p.stats.runs_started, err) ||
        !NonNegInt(*stats, "runs_completed", p.stats.runs_completed, err) ||
        !NonNegInt(*stats, "runs_failed", p.stats.runs_failed, err, false) ||
        !NonNegInt(*stats, "best_arena", p.stats.best_arena, err) ||
        !NonNegInt(*stats, "total_kills", p.stats.total_kills, err) ||
        !NonNegInt(*stats, "credits_earned", p.stats.credits_earned, err, false) ||
        !NonNegInt(*stats, "no_damage_arenas", p.stats.no_damage_arenas, err, false) ||
        !NonNegInt(*stats, "s_rank_arenas", p.stats.s_rank_arenas, err, false)) {
        return fail();
    }
    if (const auto by_character = stats->find("runs_completed_as"); by_character != stats->end()) {
        if (!by_character->is_object()) {
            err = "field 'stats.runs_completed_as' must be an object";
            return fail();
        }
        for (const auto& item : by_character->items()) {
            if (!item.value().is_number_integer() || item.value().get<std::int64_t>() < 0) {
                err = "stats.runs_completed_as entries must be non-negative integers";
                return fail();
            }
            p.stats.runs_completed_as[item.key()] = item.value().get<std::int64_t>();
        }
    }
    if (!StringSetField(*stats, "bosses_beaten", p.stats.bosses_beaten, err, false)) return fail();
    if (!StringSetField(*stats, "met_enemies", p.stats.met_enemies, err, false)) return fail();
    if (!StringSetField(*stats, "maps_fought", p.stats.maps_fought, err, false)) return fail();
    if (!StringSetField(*stats, "maps_won", p.stats.maps_won, err, false)) return fail();
    if (const auto last = stats->find("last_run_maps"); last != stats->end()) {
        if (!last->is_array() || std::any_of(last->begin(), last->end(), [](const json& v) { return !v.is_string(); })) {
            err = "field 'stats.last_run_maps' must be an array of strings";
            return fail();
        }
        p.stats.last_run_maps = last->get<std::vector<std::string>>();
    }
    if (!NonNegInt(doc, "next_run_number", p.next_run_number, err)) return fail();
    if (p.next_run_number < 1) {
        err = "next_run_number must be >= 1";
        return fail();
    }
    // The seal (the Cheaters workshop): a profile from before it has none.
    if (const auto seal = doc.find("seal"); seal != doc.end() && seal->is_object()) {
        if (const auto id = seal->find("id"); id != seal->end() && id->is_string()) p.seal_id = id->get<std::string>().substr(0, 64);
        if (const auto n = seal->find("serial"); n != seal->end() && n->is_number_unsigned()) p.seal_serial = n->get<std::uint64_t>();
    }
    const auto active = doc.find("active_run");
    if (active != doc.end() && !active->is_null()) {
        if (!active->is_object()) {
            err = "field 'active_run' must be an object or null";
            return fail();
        }
        ActiveRunCheckpoint a;
        const auto rid = active->find("run_id");
        const auto cid = active->find("character_id");
        const auto seed = active->find("seed");
        if (rid == active->end() || !rid->is_string() || cid == active->end() || !cid->is_string() ||
            seed == active->end() || !seed->is_number_integer()) {
            err = "active_run requires run_id, character_id and seed";
            return fail();
        }
        a.run_id = rid->get<std::string>();
        a.character_id = cid->get<std::string>();
        a.seed = seed->get<std::uint64_t>();
        std::int64_t cleared = 0;
        if (!NonNegInt(*active, "arenas_cleared", cleared, err) || !NonNegInt(*active, "kills", a.kills, err) ||
            !NonNegInt(*active, "credits_pending", a.credits_pending, err)) {
            return fail();
        }
        a.arenas_cleared = static_cast<int>(cleared);
        for (const auto& [key, text] : {std::pair<const char*, std::string*>{"resume", &a.resume},
                                        std::pair<const char*, std::string*>{"resume_adapter", &a.resume_adapter},
                                        std::pair<const char*, std::string*>{"fight_adapter", &a.fight_adapter}}) {
            const auto it = active->find(key);
            if (it != active->end() && it->is_object()) *text = it->dump();
        }
        if (const auto it = active->find("fight_arena"); it != active->end() && it->is_number_integer()) {
            a.fight_arena = static_cast<int>(std::clamp<std::int64_t>(it->get<std::int64_t>(), 0, 100000));
        }
        if (const auto it = active->find("fight_crashed"); it != active->end() && it->is_boolean()) a.fight_crashed = it->get<bool>();
        if (const auto it = active->find("fight_left"); it != active->end() && it->is_boolean()) a.fight_left = it->get<bool>();
        if (const auto it = active->find("fight_marks"); it != active->end() && it->is_object()) {
            for (const auto& [kind, n] : it->items()) {
                if (!kind.empty() && kind.size() <= 32 && n.is_number_integer()) {
                    a.fight_marks[kind] = static_cast<int>(std::clamp<std::int64_t>(n.get<std::int64_t>(), 0, 1000000));
                }
            }
        }
        if (const auto it = active->find("save_mismatch"); it != active->end() && it->is_boolean()) a.save_mismatch = it->get<bool>();
        p.active_run = std::move(a);
    }
    if (const auto online = doc.find("online_run"); online != doc.end()) {
        OnlineRunCheckpoint cp;
        const auto epoch = online->find("first_epoch"), character = online->find("character"), rows = online->find("arenas");
        if (!online->is_object() || epoch == online->end() || !epoch->is_number_unsigned() ||
            epoch->get<std::uint64_t>() == 0 || character == online->end() ||
            !character->is_string() || character->get_ref<const std::string&>().empty() ||
            rows == online->end() || !rows->is_array() || rows->empty()) {
            err = "invalid online run checkpoint";
            return fail();
        }
        cp.first_epoch = epoch->get<std::uint64_t>();
        cp.character_id = character->get<std::string>();
        for (const auto& row : *rows) {
            OnlineArenaEarnings a;
            std::int64_t target = 0, kills = 0;
            const auto rating = row.find("rating"), clean = row.find("no_damage");
            if (!row.is_object() || !NonNegInt(row, "target", target, err) || target == 0 || target > INT32_MAX ||
                !NonNegInt(row, "kills", kills, err) || kills > target || !NonNegInt(row, "credits", a.credits, err) ||
                rating == row.end() || !rating->is_string() || clean == row.end() || !clean->is_boolean() ||
                (!cp.arenas.empty() && !cp.arenas.back().rating && !cp.arenas.back().stop)) {
                err = "invalid online arena earnings";
                return fail();
            }
            if (const auto stop = row.find("stop"); stop != row.end()) {
                // A fight-less "?" stop (2026-12-21), written as a zero C clear.
                if (!stop->is_boolean() || !stop->get<bool>() || target != 1 || kills != 0 || a.credits != 0 ||
                    rating->get_ref<const std::string&>() != "C" || clean->get<bool>()) {
                    err = "invalid online stop"; return fail();
                }
                cp.arenas.push_back(OnlineArenaEarnings::Stop());
                continue;
            }
            a.target = static_cast<int>(target);
            a.kills = static_cast<int>(kills);
            a.no_damage = clean->get<bool>();
            const auto& label = rating->get_ref<const std::string&>();
            a.rating = ParseRating(label);
            if ((!label.empty() && !a.rating) || (!a.rating && a.no_damage)) {
                err = "invalid online arena rating"; return fail();
            }
            // A boss beaten (real bosses online, 2026-12-09): a stage, in a cleared arena.
            if (const auto boss = row.find("boss"); boss != row.end()) {
                if (!boss->is_number_integer() || boss->get<std::int64_t>() < 0 || boss->get<std::int64_t>() > 9999 || !a.rating) {
                    err = "invalid online arena boss"; return fail();
                }
                a.boss = static_cast<int>(boss->get<std::int64_t>());
            }
            // NIGHTMARE online (2026-12-23): the boss beaten was a Nightmare.
            if (const auto nightmare = row.find("nightmare"); nightmare != row.end()) {
                if (!nightmare->is_boolean() || (nightmare->get<bool>() && a.boss < 0)) {
                    err = "invalid online arena nightmare"; return fail();
                }
                a.nightmare = nightmare->get<bool>();
            }
            if (const auto climbed = row.find("both_climbed"); climbed != row.end()) {
                if (!climbed->is_boolean() || (climbed->get<bool>() && a.boss < 0)) {
                    err = "invalid online arena both_climbed"; return fail();
                }
                a.both_climbed = climbed->get<bool>();
            }
            if (const auto cult = row.find("cult"); cult != row.end()) {
                if (!cult->is_boolean()) {
                    err = "invalid online arena cult"; return fail();
                }
                a.cult = cult->get<bool>();
            }
            if (const auto cut = row.find("cut"); cut != row.end()) {
                // END THIS ARENA online (2026-12-09): always a C, never with a boss beaten.
                if (!cut->is_boolean() || (cut->get<bool>() && (a.rating != Rating::C || a.boss >= 0))) {
                    err = "invalid online arena cut"; return fail();
                }
                a.cut = cut->get<bool>();
            }
            if (const auto plus = row.find("plus"); plus != row.end() && plus->is_boolean()) a.plus = plus->get<bool>() && a.rating;
            if (const auto own = row.find("own_kills"); own != row.end() && own->is_number_integer()) {
                a.own_kills = static_cast<int>(std::clamp<std::int64_t>(own->get<std::int64_t>(), -1, 100000));
            }
            if (const auto stop = row.find("stop_credits"); stop != row.end()) {
                if (!stop->is_number_integer() || stop->get<std::int64_t>() < 0 || stop->get<std::int64_t>() > 1000000) {
                    err = "invalid online arena stop credits"; return fail();
                }
                a.stop_credits = stop->get<std::int64_t>();
            }
            if (const auto score = row.find("score"); score != row.end()) {
                if (!score->is_number_integer() || score->get<std::int64_t>() < 0 || score->get<std::int64_t>() > 1000000000000LL) {
                    err = "invalid online arena score"; return fail();
                }
                a.score = score->get<std::int64_t>();
            }
            if (const auto kinds = row.find("kinds"); kinds != row.end()) {
                // This player's kills by kind (2026-12-21): each within the team's kills.
                std::int64_t n[4] = {};
                const char* keys[4] = {"headshots", "melee", "explosive", "handgun"};
                bool good = kinds->is_object();
                for (int i = 0; good && i < 4; ++i) {
                    const auto it = kinds->find(keys[i]);
                    good = it != kinds->end() && it->is_number_integer() && it->get<std::int64_t>() >= 0 && it->get<std::int64_t>() <= kills;
                    if (good) n[i] = it->get<std::int64_t>();
                }
                const auto other = good ? kinds->find("other") : kinds->end(), hit = good ? kinds->find("hit") : kinds->end();
                if (!good || other == kinds->end() || !other->is_boolean() || hit == kinds->end() || !hit->is_boolean()) {
                    err = "invalid online arena kinds"; return fail();
                }
                a.kinds = true;
                a.own_headshots = static_cast<int>(n[0]);
                a.own_melee = static_cast<int>(n[1]);
                a.own_explosive = static_cast<int>(n[2]);
                a.own_handgun = static_cast<int>(n[3]);
                a.own_other = other->get<bool>();
                a.own_hit = hit->get<bool>();
            }
            // The arena's row on the boards (2026-12-21): its map's stage, its seconds and the team's hits.
            if (const auto stage = row.find("stage"); stage != row.end()) {
                if (!stage->is_number_integer() || stage->get<std::int64_t>() < 0 || stage->get<std::int64_t>() > 65535) {
                    err = "invalid online arena stage"; return fail();
                }
                a.stage = static_cast<int>(stage->get<std::int64_t>());
            }
            if (const auto seconds = row.find("seconds"); seconds != row.end()) {
                if (!seconds->is_number() || !std::isfinite(seconds->get<double>()) || seconds->get<double>() < 0.0 ||
                    seconds->get<double>() > 1.0e7) {
                    err = "invalid online arena seconds"; return fail();
                }
                a.seconds = seconds->get<double>();
            }
            if (const auto hits = row.find("hits"); hits != row.end()) {
                if (!hits->is_number_integer() || hits->get<std::int64_t>() < 0 || hits->get<std::int64_t>() > 1000000) {
                    err = "invalid online arena hits"; return fail();
                }
                a.hits = static_cast<int>(hits->get<std::int64_t>());
            }
            cp.arenas.push_back(a);
        }
        if (const auto asc = online->find("ascension"); asc != online->end()) {
            if (!asc->is_number_integer() || asc->get<std::int64_t>() < 0 || asc->get<std::int64_t>() > 1000) {
                err = "invalid online run ascension";
                return fail();
            }
            cp.ascension = static_cast<int>(asc->get<std::int64_t>());
        }
        if (const auto counted = online->find("ach_counted"); counted != online->end() && counted->is_number_integer())
            cp.ach_counted = static_cast<int>(std::clamp<std::int64_t>(counted->get<std::int64_t>(), 0, 100000));
        if (const auto stops = online->find("stops_counted"); stops != online->end() && stops->is_number_integer())
            cp.stops_counted = static_cast<int>(std::clamp<std::int64_t>(stops->get<std::int64_t>(), 0, 100000));
        if (const auto planned = online->find("nightmares"); planned != online->end()) {
            if (!planned->is_boolean()) {
                err = "invalid online run nightmares";
                return fail();
            }
            cp.nightmares = planned->get<bool>();
        }
        if (const auto em = online->find("enhanced_movement"); em != online->end()) {
            if (!em->is_boolean()) {
                err = "invalid online run enhanced_movement";
                return fail();
            }
            cp.enhanced_movement = em->get<bool>();
        }
        if (const auto unranked = online->find("unranked"); unranked != online->end()) {
            if (!unranked->is_boolean()) {
                err = "invalid online run unranked";
                return fail();
            }
            cp.unranked = unranked->get<bool>();
        }
        if (const auto day = online->find("daily"); day != online->end()) {
            if (!day->is_string() || !ValidDailyDate(day->get_ref<const std::string&>())) {
                err = "invalid online run daily";
                return fail();
            }
            cp.daily_date = day->get<std::string>();
        }
        if (const auto go = online->find("continue"); go != online->end()) {
            const auto host = go->find("host"), partner = go->find("partner"), resume = go->find("resume"), own = go->find("own");
            if (!go->is_object() || host == go->end() || !host->is_boolean() || partner == go->end() || !partner->is_string() ||
                resume == go->end() || !resume->is_string() || own == go->end() || !own->is_string() ||
                own->get_ref<const std::string&>().empty() || (host->get<bool>() && resume->get_ref<const std::string&>().empty())) {
                err = "invalid online run continuation";
                return fail();
            }
            const auto before = go->find("previous_own"), fight = go->find("fight");
            if ((before != go->end() && !before->is_string()) || (fight != go->end() && !fight->is_string())) {
                err = "invalid online run continuation";
                return fail();
            }
            cp.host = host->get<bool>();
            cp.partner = partner->get<std::string>();
            cp.resume = resume->get<std::string>();
            cp.own = own->get<std::string>();
            if (before != go->end()) cp.previous_own = before->get<std::string>();
            if (fight != go->end()) cp.fight = fight->get<std::string>();
        }
        p.online_run = std::move(cp);
    }
    if (const auto daily = doc.find("daily"); daily != doc.end()) {
        const auto days = daily->is_object() ? daily->find("days") : daily->end();
        if (!daily->is_object() || days == daily->end() || !days->is_array()) {
            err = "field 'daily' must be an object with its days";
            return fail();
        }
        for (const json& day : *days) {
            DailyRecord r;
            if (!DailyFromJson(day, r, err)) return fail();
            p.daily.push_back(std::move(r));
        }
        if (const auto best = daily->find("best"); best != daily->end()) {
            DailyRecord r;
            if (!DailyFromJson(*best, r, err)) return fail();
            p.daily_best = std::move(r);
        }
    }
    if (const auto coop = doc.find("coop_daily"); coop != doc.end()) {
        const auto days = coop->is_object() ? coop->find("days") : coop->end();
        if (!coop->is_object() || days == coop->end() || !days->is_array()) {
            err = "field 'coop_daily' must be an object with its days";
            return fail();
        }
        for (const json& day : *days) {
            DailyRecord r;
            if (!DailyFromJson(day, r, err)) return fail();
            p.coop_daily.push_back(std::move(r));
        }
        if (const auto best = coop->find("best"); best != coop->end()) {
            DailyRecord r;
            if (!DailyFromJson(*best, r, err)) return fail();
            p.coop_daily_best = std::move(r);
        }
    }
    if (const auto style = doc.find("style"); style != doc.end()) {
        const auto runs = style->is_object() ? style->find("runs") : style->end();
        if (!style->is_object() || runs == style->end() || !runs->is_number_integer() || runs->get<std::int64_t>() < 0) {
            err = "field 'style' must be an object with its runs";
            return fail();
        }
        p.style_runs = runs->get<std::int64_t>();
        if (const auto best = style->find("best"); best != style->end()) {
            StyleRecord r;
            if (!StyleFromJson(*best, r, err)) return fail();
            p.style_best = std::move(r);
        }
    }
    if (const auto unranked = doc.find("unranked"); unranked != doc.end()) {  // RANKING's last pick (2026-12-24)
        if (!unranked->is_boolean()) {
            err = "field 'unranked' must be true or false";
            return fail();
        }
        p.unranked_pick = unranked->get<bool>();
    }
    if (const auto board = doc.find("leaderboard"); board != doc.end()) {
        const auto outbox = board->is_object() ? board->find("outbox") : board->end();
        if (!board->is_object() || outbox == board->end() || !outbox->is_array()) {
            err = "field 'leaderboard' must be an object with its outbox";
            return fail();
        }
        for (const json& entry : *outbox) {
            if (!entry.is_string()) {
                err = "the leaderboard outbox holds a record that is not text";
                return fail();
            }
            p.leaderboard_outbox.push_back(entry.get<std::string>());
        }
    }
    if (const auto asc = doc.find("ascension"); asc != doc.end()) {
        const auto open = asc->is_object() ? asc->find("open") : asc->end();
        const auto pick = asc->is_object() ? asc->find("pick") : asc->end();
        if (!asc->is_object() || open == asc->end() || !open->is_number_integer() || open->get<std::int64_t>() < 0 ||
            open->get<std::int64_t>() > 1000 || pick == asc->end() || !pick->is_number_integer() || pick->get<std::int64_t>() < -1 ||
            pick->get<std::int64_t>() > 1000) {
            err = "field 'ascension' must be an object with its open level and pick";
            return fail();
        }
        p.ascension.open = static_cast<int>(open->get<std::int64_t>());
        p.ascension.pick = static_cast<int>(pick->get<std::int64_t>());
        if (const auto won = asc->find("won"); won != asc->end()) {
            if (!won->is_object()) {
                err = "field 'ascension.won' must be an object of character id: level";
                return fail();
            }
            for (const auto& [id, level] : won->items()) {
                if (!level.is_number_integer() || level.get<std::int64_t>() < 0 || level.get<std::int64_t>() > 1000) {
                    err = "field 'ascension.won' holds a level that is not a whole number from 0";
                    return fail();
                }
                p.ascension.won[id] = static_cast<int>(level.get<std::int64_t>());
            }
        }
        // Each seat's curse kept for its next Cursed start (optional: profiles from before 2026-12-20 have none). One that no
        // longer exists is drawn anew (GrantAscensionCurse).
        if (const auto kept = asc->find("kept_curse"); kept != asc->end()) {
            if (!kept->is_array() || kept->size() > 4 || !std::all_of(kept->begin(), kept->end(), [](const json& c) { return c.is_string(); })) {
                err = "field 'ascension.kept_curse' must be a list of at most four curse ids";
                return fail();
            }
            p.ascension.kept_curse = kept->get<std::vector<std::string>>();
        }
    }
    // Achievements (rm/achievements.h; optional: profiles from before 2026-12-10 have none).
    if (const auto ach = doc.find("achievements"); ach != doc.end()) {
        if (!ach->is_object()) {
            err = "field 'achievements' must be an object";
            return fail();
        }
        AchievementsRecord& a = p.achievements;
        if (const auto c = ach->find("counters"); c != ach->end()) {
            if (!c->is_object()) {
                err = "field 'achievements.counters' must be an object of name: count";
                return fail();
            }
            for (const auto& [id, n] : c->items()) {
                if (!n.is_number_integer() || n.get<std::int64_t>() < 0) {
                    err = "field 'achievements.counters' holds a count that is not a whole number from 0";
                    return fail();
                }
                a.counters[id] = n.get<std::int64_t>();
            }
        }
        if (const auto e = ach->find("earned"); e != ach->end()) {
            if (!e->is_object()) {
                err = "field 'achievements.earned' must be an object of id: {tier, at}";
                return fail();
            }
            for (const auto& [id, mark] : e->items()) {
                const auto tier = mark.is_object() ? mark.find("tier") : mark.end();
                if (!mark.is_object() || tier == mark.end() || !tier->is_number_integer() || tier->get<std::int64_t>() < 1 ||
                    tier->get<std::int64_t>() > 100) {
                    err = "field 'achievements.earned' holds an entry without a tier from 1";
                    return fail();
                }
                AchievementMark m;
                m.tier = static_cast<int>(tier->get<std::int64_t>());
                if (const auto at = mark.find("at"); at != mark.end() && at->is_string()) m.at = at->get<std::string>();
                if (const auto times = mark.find("times"); times != mark.end() && times->is_number_integer()) {
                    m.times = static_cast<int>(std::clamp<std::int64_t>(times->get<std::int64_t>(), 0, 1000000));
                }
                a.earned[id] = std::move(m);
            }
        }
        if (!StringSetField(*ach, "unseen", a.unseen, err, false)) return fail();
        if (const auto pins = ach->find("pins"); pins != ach->end()) {
            if (!pins->is_array()) {
                err = "field 'achievements.pins' must be a list of ids";
                return fail();
            }
            for (const auto& pin : *pins) {
                if (pin.is_string() && a.pins.size() < 3) a.pins.push_back(pin.get<std::string>());
            }
        }
        if (const auto t = ach->find("title"); t != ach->end() && t->is_string()) a.title = t->get<std::string>();
        if (const auto b = ach->find("badge"); b != ach->end() && b->is_string()) a.badge = b->get<std::string>();
        if (const auto pl = ach->find("plate"); pl != ach->end() && pl->is_string()) a.plate = pl->get<std::string>();
        if (const auto co = ach->find("colour"); co != ach->end() && co->is_string()) a.colour = co->get<std::string>();
        if (!StringSetField(*ach, "looks_seen", a.looks_seen, err, false)) return fail();
        if (const auto w = ach->find("welcomed"); w != ach->end() && w->is_boolean()) a.welcomed = w->get<bool>();
        if (const auto w = ach->find("welcome_count"); w != ach->end() && w->is_number_integer()) {
            a.welcome_count = static_cast<int>(std::max<std::int64_t>(0, w->get<std::int64_t>()));
        }
    }
    // The Credits crates (rm/crates.h; optional: profiles from before 2026-12-27 have none). A drop that doesn't read is
    // refused with the file (it would be a look lost); an unknown gun or finish stays (a later catalogue may know it).
    if (const auto cr = doc.find("crates"); cr != doc.end()) {
        if (!cr->is_object()) {
            err = "field 'crates' must be an object";
            return fail();
        }
        CratesRecord& c = p.crates;
        const auto whole = [&](const json& obj, const char* key, std::int64_t lo, std::int64_t hi, std::int64_t& out) {
            const auto it = obj.find(key);
            if (it == obj.end()) return true;
            if (!it->is_number_integer() || it->get<std::int64_t>() < lo || it->get<std::int64_t>() > hi) {
                err = std::string("field 'crates.") + key + "' must be a whole number from " + std::to_string(lo);
                return false;
            }
            out = it->get<std::int64_t>();
            return true;
        };
        if (const auto ds = cr->find("drops"); ds != cr->end()) {
            if (!ds->is_array()) {
                err = "field 'crates.drops' must be a list";
                return fail();
            }
            for (const json& d : *ds) {
                const auto text = [&](const char* key) {
                    const auto it = d.is_object() ? d.find(key) : d.end();
                    return it != d.end() && it->is_string() ? it->get<std::string>() : std::string();
                };
                CrateDrop drop;
                std::int64_t pattern = 0, wear = 0;
                if (!d.is_object() || !whole(d, "serial", 1, std::numeric_limits<std::int64_t>::max(), drop.serial) || !whole(d, "pattern", 1, 1000000, pattern) ||
                    !whole(d, "wear", 0, 2, wear) || text("gun").empty() || text("finish").empty() || drop.serial < 1 || pattern < 1) {
                    if (err.empty()) err = "field 'crates.drops' holds a drop without its serial, gun, finish, pattern or wear";
                    return fail();
                }
                drop.crate = text("crate");
                drop.gun = text("gun");
                drop.finish = text("finish");
                drop.pattern = static_cast<int>(pattern);
                drop.wear = static_cast<int>(wear);
                drop.at = text("at");
                c.drops.push_back(std::move(drop));
            }
        }
        if (!whole(*cr, "next_serial", 1, std::numeric_limits<std::int64_t>::max(), c.next_serial) || !whole(*cr, "opened", 0, std::numeric_limits<std::int64_t>::max(), c.opened)) return fail();
        std::int64_t free = 0;
        if (!whole(*cr, "free", 0, 1000000, free)) return fail();
        c.free = static_cast<int>(free);
        for (const CrateDrop& d : c.drops) c.next_serial = std::max(c.next_serial, d.serial + 1);
        if (!StringSetField(*cr, "looks", c.looks, err, false) || !StringSetField(*cr, "poses", c.poses, err, false) ||
            !StringSetField(*cr, "free_given", c.free_given, err, false) || !StringSetField(*cr, "unseen", c.unseen, err, false))
            return fail();
        if (const auto w = cr->find("worn"); w != cr->end()) {
            if (!w->is_object()) {
                err = "field 'crates.worn' must be an object of gun: serial";
                return fail();
            }
            for (const auto& [gun, serial] : w->items()) {
                if (serial.is_number_integer() && serial.get<std::int64_t>() > 0) c.worn[gun] = serial.get<std::int64_t>();
            }
        }
        const auto slot = [&](const char* key, std::string& into) {
            if (const auto it = cr->find(key); it != cr->end() && it->is_string()) into = it->get<std::string>();
        };
        slot("plate", c.plate);
        slot("title", c.title);
        slot("badge", c.badge);
        slot("colour", c.colour);
        slot("pose", c.pose);
        // The taunts' set (2026-12-29); a profile from before it wears OWN TAUNT on top and its clear pose beside it.
        if (const auto t = cr->find("taunts"); t != cr->end() && t->is_array()) {
            c.taunts = {};
            for (std::size_t i = 0; i < c.taunts.size() && i < t->size(); ++i)
                if ((*t)[i].is_string()) c.taunts[i] = (*t)[i].get<std::string>();
        } else {
            c.taunts = {"own", c.pose == "random" ? std::string() : c.pose, "", ""};
        }
    }
    return out;
}

/// Schema 0 (pre-release prototype, no checksum):
///   {"schema_version":0,"credits":N,"unlocks":["character:jill","perk:x","weapon:y"],
///    "runs_started":N,"runs_completed":N,"banked_runs":["run_0001"],"next_run":N}
Result<ParsedProfile> MigrateV0(const json& doc) {
    std::string err;
    const auto fail = [&err]() {
        return Result<ParsedProfile>(Status::Error(ErrorCode::ParseError, "v0 validation failed: " + err));
    };
    ParsedProfile out;
    out.migrated_from = 0;
    Profile& p = out.profile;
    std::int64_t credits = 0;
    if (!NonNegInt(doc, "credits", credits, err)) return fail();
    StringMap<std::int64_t> txs;
    StringSet banked;
    if (!StringSetField(doc, "banked_runs", banked, err, false)) return fail();
    for (const std::string& run : banked) txs.emplace(BankTxId(run), 0);
    p.credits = Ledger::Restore(credits, std::move(txs));
    StringSet unlocks;
    if (!StringSetField(doc, "unlocks", unlocks, err, false)) return fail();
    for (const std::string& u : unlocks) {
        const auto colon = u.find(':');
        const std::string kind = u.substr(0, colon);
        const std::string id = colon == std::string::npos ? std::string() : u.substr(colon + 1);
        if (id.empty()) {
            err = "unlock entry '" + u + "' must look like '<kind>:<id>'";
            return fail();
        }
        if (kind == "character") {
            p.unlocked_characters.insert(id);
        } else if (kind == "perk") {
            p.unlocked_perks.insert(id);
        } else if (kind == "weapon") {
            p.unlocked_weapons.insert(id);
        } else {
            err = "unknown unlock kind '" + kind + "'";
            return fail();
        }
    }
    if (!NonNegInt(doc, "runs_started", p.stats.runs_started, err, false) ||
        !NonNegInt(doc, "runs_completed", p.stats.runs_completed, err, false)) {
        return fail();
    }
    std::int64_t next = p.stats.runs_started + 1;
    if (!NonNegInt(doc, "next_run", next, err, false)) return fail();
    p.next_run_number = std::max<std::int64_t>(next, p.stats.runs_started + 1);
    return out;
}

bool ReadWhole(const fs::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return !in.bad();
}

/// Writes and flushes to stable storage (best effort fsync/_commit).
bool WriteDurable(const fs::path& path, const std::string& data) {
    std::FILE* f = nullptr;
#if defined(_WIN32)
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0) f = nullptr;
#else
    f = std::fopen(path.c_str(), "wb");
#endif
    if (f == nullptr) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fflush(f) == 0 && ok;
#if defined(_WIN32)
    ok = _commit(_fileno(f)) == 0 && ok;
#else
    ok = fsync(fileno(f)) == 0 && ok;
#endif
    ok = std::fclose(f) == 0 && ok;
    return ok;
}

}  // namespace

std::string BankTxId(std::string_view run_id) { return std::string(kBankPrefix) + std::string(run_id); }

bool Profile::IsRunBanked(std::string_view run_id) const { return credits.Contains(BankTxId(run_id)); }

const DailyRecord* Profile::DailyFor(std::string_view date) const {
    for (const DailyRecord& r : daily) {
        if (r.date == date) return &r;
    }
    return nullptr;
}

const DailyRecord* Profile::CoopDailyFor(std::string_view date) const {
    for (const DailyRecord& r : coop_daily) {
        if (r.date == date) return &r;
    }
    return nullptr;
}

std::vector<std::string> Profile::BankedRunIds() const {
    std::vector<std::string> ids;
    for (const auto& [tx, delta] : credits.transactions()) {
        if (tx.rfind(kBankPrefix, 0) == 0) ids.push_back(tx.substr(kBankPrefix.size()));
    }
    return ids;
}

TxResult BankRunCredits(Profile& profile, std::string_view run_id, std::int64_t amount) {
    if (run_id.empty()) return TxResult::InvalidId;
    return profile.credits.Credit(BankTxId(run_id), amount);
}

std::string SerializeProfile(const Profile& profile) {
    json body = Body(profile);
    const std::string checksum = Checksum(body);
    body["checksum"] = checksum;
    return body.dump(2) + "\n";
}

Result<ParsedProfile> ParseProfile(std::string_view json_text) {
    json doc;
    try {
        doc = json::parse(json_text);
    } catch (const json::exception& e) {
        return Status::Error(ErrorCode::ParseError, std::string("invalid JSON: ") + e.what());
    }
    if (!doc.is_object()) return Status::Error(ErrorCode::ParseError, "profile must be a JSON object");
    const auto ver = doc.find("schema_version");
    if (ver == doc.end() || !ver->is_number_integer()) {
        return Status::Error(ErrorCode::ParseError, "missing integer schema_version");
    }
    const std::int64_t version = ver->get<std::int64_t>();
    if (version == 0) return MigrateV0(doc);
    if (version == kProfileSchemaVersion) return ParseV1(doc);
    return Status::Error(ErrorCode::ParseError,
                         "unsupported schema_version " + std::to_string(version) + " (this build reads 0.." +
                             std::to_string(kProfileSchemaVersion) + ")");
}

std::string_view ProfileSourceName(ProfileSource s) {
    switch (s) {
        case ProfileSource::Main: return "main";
        case ProfileSource::Backup: return "backup";
        case ProfileSource::Default: return "default";
    }
    return "default";
}

// What a write did, for the caller's thread to report (a background save's events wait for PumpBackground).
struct ProfileStore::Written {
    Status status = Status::Success();
    std::string backup_error;  // the .bak copy failed (the save itself may still be fine)
    std::size_t bytes = 0;
    std::int64_t credits = 0;
    std::uint64_t serial = 0;  // the profile's seal_serial (its ProfileSaved event says it: the seal follows what is on disk)
};

struct ProfileStore::Worker {
    std::mutex mutex;
    std::condition_variable wake, idle;
    std::optional<std::tuple<std::string, std::int64_t, std::uint64_t>> pending;  // the text to write, its credits, its serial
    bool busy = false;
    bool stop = false;
    std::vector<Written> finished;
    std::thread thread;
};

ProfileStore::ProfileStore(std::filesystem::path main_path, IEventSink* sink)
    : main_(std::move(main_path)), sink_(sink) {}

ProfileStore::~ProfileStore() { SetBackground(false); }

void ProfileStore::SetBackground(bool on) {
    if (on == background()) return;
    if (!on) {
        {
            std::lock_guard lock(worker_->mutex);
            worker_->stop = true;  // the worker writes what still waits, then ends
        }
        worker_->wake.notify_all();
        worker_->thread.join();
        std::unique_ptr<Worker> done = std::move(worker_);
        for (const Written& w : done->finished) {
            if (!w.status.ok() && sink_ != nullptr) {
                Event e;
                e.type = EventType::Error;
                e.level = EventLevel::Error;
                e.Add("operation", "profile_save_background").Add("message", w.status.message);
                sink_->OnEvent(e);
            }
        }
        return;
    }
    worker_ = std::make_unique<Worker>();
    Worker* w = worker_.get();
    w->thread = std::thread([this, w] {
        std::unique_lock lock(w->mutex);
        for (;;) {
            w->wake.wait(lock, [w] { return w->pending.has_value() || w->stop; });
            if (!w->pending) break;  // stopping with nothing left
            auto job = std::move(*w->pending);
            w->pending.reset();
            w->busy = true;
            lock.unlock();
            Written out;
            out.status = WriteText(std::get<0>(job), std::get<1>(job), std::get<2>(job), false, &out);
            lock.lock();
            w->busy = false;
            w->finished.push_back(std::move(out));
            w->idle.notify_all();
        }
        w->idle.notify_all();
    });
}

Status ProfileStore::SaveInBackground(const Profile& profile) {
    if (!background()) return Save(profile);
    std::string text = SerializeProfile(profile);
    {
        std::lock_guard lock(worker_->mutex);
        worker_->pending.emplace(std::move(text), profile.credits.balance(), profile.seal_serial);  // replaces one still waiting
    }
    worker_->wake.notify_one();
    return Status::Success();
}

void ProfileStore::Flush() {
    if (!background()) return;
    std::unique_lock lock(worker_->mutex);
    worker_->idle.wait(lock, [this] { return !worker_->pending && !worker_->busy; });
}

std::vector<Status> ProfileStore::PumpBackground() {
    std::vector<Status> failures;
    if (!background()) return failures;
    std::vector<Written> finished;
    {
        std::lock_guard lock(worker_->mutex);
        finished.swap(worker_->finished);
    }
    for (const Written& w : finished) {
        if (sink_ != nullptr && !w.backup_error.empty()) {
            Event e;
            e.type = EventType::Error;
            e.level = EventLevel::Error;
            e.Add("operation", "profile_backup").Add("message", w.backup_error);
            sink_->OnEvent(e);
        }
        if (!w.status.ok()) {
            failures.push_back(w.status);
        } else if (sink_ != nullptr) {
            Event e;
            e.type = EventType::ProfileSaved;
            e.level = EventLevel::Debug;
            e.Add("path", rm::PathText(main_)).Add("credits", w.credits).Add("bytes", w.bytes).Add("background", true).Add("serial", w.serial);
            sink_->OnEvent(e);
        }
    }
    return failures;
}

std::filesystem::path ProfileStore::backup_path() const {
    fs::path p = main_;
    p += ".bak";
    return p;
}

std::filesystem::path ProfileStore::temp_path() const {
    fs::path p = main_;
    p += ".tmp";
    return p;
}

ProfileLoadResult ProfileStore::Load() {
    Flush();
    ProfileLoadResult result;
    auto emit_error = [this](const std::string& op, const std::string& message, const fs::path& path,
                             const fs::path& preserved) {
        if (sink_ == nullptr) return;
        Event e;
        e.type = EventType::Error;
        e.level = EventLevel::Error;
        e.Add("operation", op).Add("message", message).Add("path", rm::PathText(path));
        if (!preserved.empty()) e.Add("preserved_as", rm::PathText(preserved));
        sink_->OnEvent(e);
    };

    auto try_load = [&](const fs::path& path, ProfileSource source) -> bool {
        std::error_code ec;
        if (!fs::exists(path, ec)) return false;
        std::string text;
        if (!ReadWhole(path, text)) {
            const std::string msg = rm::PathText(path.filename()) + ": cannot read file";
            result.errors.push_back(msg);
            emit_error("profile_load", msg, path, {});
            return false;
        }
        Result<ParsedProfile> parsed = ParseProfile(text);
        if (parsed.ok()) {
            result.profile = parsed.value().profile;
            result.migrated_from = parsed.value().migrated_from;
            result.source = source;
            return true;
        }
        // Preserve the rejected file for inspection; never delete user data.
        fs::path preserved;
        for (int n = 1; n < 10000; ++n) {
            fs::path candidate = main_;
            candidate += ".corrupt-" + std::to_string(n);
            if (!fs::exists(candidate, ec)) {
                preserved = candidate;
                break;
            }
        }
        if (!preserved.empty()) {
            fs::rename(path, preserved, ec);
            if (ec) preserved.clear();
        }
        const std::string msg = rm::PathText(path.filename()) + ": " + parsed.status().message;
        result.errors.push_back(msg);
        if (!preserved.empty()) result.preserved.push_back(preserved);
        emit_error("profile_load", msg, path, preserved);
        return false;
    };

    if (!try_load(main_, ProfileSource::Main) && !try_load(backup_path(), ProfileSource::Backup)) {
        result.profile = Profile{};
        result.source = ProfileSource::Default;
    }
    if (sink_ != nullptr) {
        Event e;
        e.type = EventType::ProfileLoaded;
        e.Add("source", ProfileSourceName(result.source))
            .Add("migrated_from", result.migrated_from)
            .Add("credits", result.profile.credits.balance())
            .Add("errors", result.errors.size());
        sink_->OnEvent(e);
    }
    return result;
}

Status ProfileStore::Save(const Profile& profile) {
    Flush();  // a background save still waiting goes first
    return WriteText(SerializeProfile(profile), profile.credits.balance(), profile.seal_serial, true, nullptr);
}

Status ProfileStore::WriteText(const std::string& text, std::int64_t credits, std::uint64_t serial, bool emit, Written* out) {
    std::error_code ec;
    if (main_.has_parent_path()) fs::create_directories(main_.parent_path(), ec);

    const fs::path tmp = temp_path();
    if (!WriteDurable(tmp, text)) {
        return Status::Error(ErrorCode::PersistenceFailed, "cannot write " + rm::PathText(tmp));
    }
    // Keep the previous file as .bak only if it is still a valid profile, so a corrupt main
    // never overwrites a good backup.
    if (fs::exists(main_, ec)) {
        std::string previous;
        if (ReadWhole(main_, previous) && ParseProfile(previous).ok()) {
            fs::copy_file(main_, backup_path(), fs::copy_options::overwrite_existing, ec);
            if (ec && out != nullptr) out->backup_error = ec.message();
            if (ec && emit && sink_ != nullptr) {
                Event e;
                e.type = EventType::Error;
                e.level = EventLevel::Error;
                e.Add("operation", "profile_backup").Add("message", ec.message());
                sink_->OnEvent(e);
            }
        }
    }
    ec.clear();
    fs::rename(tmp, main_, ec);  // replaces the existing file (MoveFileEx REPLACE_EXISTING on MSVC)
    if (ec) {
        return Status::Error(ErrorCode::PersistenceFailed, "cannot replace " + rm::PathText(main_) + ": " + ec.message());
    }
    if (out != nullptr) {
        out->bytes = text.size();
        out->credits = credits;
        out->serial = serial;
    }
    if (emit && sink_ != nullptr) {
        Event e;
        e.type = EventType::ProfileSaved;
        e.level = EventLevel::Debug;
        e.Add("path", rm::PathText(main_)).Add("credits", credits).Add("bytes", text.size()).Add("serial", serial);
        sink_->OnEvent(e);
    }
    return Status::Success();
}

}  // namespace rm
