// The online leaderboards' client side (rm/leaderboard.h).
#include "rm/leaderboard.h"
#include "rm/receipt.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include <nlohmann/json.hpp>

namespace rm::leaderboard {

using json = nlohmann::json;

namespace {

constexpr char kHex[] = "0123456789abcdef";

bool IsHex(std::string_view s, std::size_t n) {
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// "xxxxxxxx-xxxx-4xxx-[89ab]xxx-xxxxxxxxxxxx", lowercase: the shape the service checks (functions/_shared/http.ts).
bool IsUuid(std::string_view s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash != (s[i] == '-')) return false;
        if (!dash && !IsHex(s.substr(i, 1), 1)) return false;
    }
    return true;
}

bool NameChar(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == ' ' || c == '.' || c == '_' || c == '-';
}

}  // namespace

Identity NewIdentity(const std::array<std::uint8_t, 48>& random) {
    std::array<std::uint8_t, 16> b{};
    std::copy_n(random.begin(), 16, b.begin());
    b[6] = static_cast<std::uint8_t>((b[6] & 0x0F) | 0x40);  // version 4
    b[8] = static_cast<std::uint8_t>((b[8] & 0x3F) | 0x80);  // the RFC 4122 variant
    Identity who;
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) who.id += '-';
        who.id += kHex[b[i] >> 4];
        who.id += kHex[b[i] & 0x0F];
    }
    for (std::size_t i = 16; i < random.size(); ++i) {
        who.secret += kHex[random[i] >> 4];
        who.secret += kHex[random[i] & 0x0F];
    }
    std::string tag = who.id.substr(0, 4);
    for (char& c : tag) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    who.name = "MERCENARY_" + tag;
    return who;
}

bool Valid(const Identity& who) { return IsUuid(who.id) && IsHex(who.secret, 64) && !CleanName(who.name).empty(); }

std::string SerializeIdentity(const Identity& who) {
    const json j = {{"schema", 1},
                    {"id", who.id},
                    {"secret", who.secret},
                    {"name", who.name},
                    {"enabled", who.enabled},
                    {"notice_seen", who.notice_seen},
                    {"registered_name", who.registered_name}};
    return j.dump(2);
}

std::optional<Identity> ParseIdentity(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object() || j.value("schema", 0) != 1) return std::nullopt;
    Identity who;
    try {
        who.id = j.value("id", std::string());
        who.secret = j.value("secret", std::string());
        who.name = j.value("name", std::string());
        who.enabled = j.value("enabled", true);
        who.notice_seen = j.value("notice_seen", false);
        who.registered_name = j.value("registered_name", std::string());
    } catch (const json::exception&) {
        return std::nullopt;
    }
    if (!IsUuid(who.id) || !IsHex(who.secret, 64)) return std::nullopt;
    // A name edited by hand that the service would refuse goes back to the default.
    const std::string clean = CleanName(who.name);
    if (clean.empty()) {
        std::string tag = who.id.substr(0, 4);
        for (char& c : tag) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        who.name = "MERCENARY_" + tag;
    } else {
        who.name = clean;
    }
    return who;
}

std::string CleanName(std::string_view name) {
    std::string out;
    bool space = false;
    for (char c : name) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            space = !out.empty();
            continue;
        }
        if (!NameChar(c)) return {};
        if (space) out += ' ';
        space = false;
        out += c;
    }
    if (out.size() < 2 || out.size() > kNameMax) return {};
    return out;
}

std::string NameWithoutLast(std::string_view name) {
    return name.empty() ? std::string() : std::string(name.substr(0, name.size() - 1));
}

std::string NameWith(std::string_view name, char c) {
    if (!NameChar(c) || name.size() >= kNameMax) return std::string(name);
    if (c == ' ' && (name.empty() || name.back() == ' ')) return std::string(name);  // never two spaces, nor one first
    return std::string(name) + c;
}

std::string RegisterBody(const Identity& who) {
    return json{{"id", who.id}, {"secret", who.secret}, {"name", who.name}}.dump();
}

std::string SubmitBody(const Identity& who, std::string_view receipt_json) {
    json receipt = json::parse(receipt_json, nullptr, false);
    if (receipt.is_discarded()) receipt = nullptr;  // the service refuses it ("not a record"): it leaves the outbox
    return json{{"id", who.id}, {"secret", who.secret}, {"receipt", std::move(receipt)}}.dump();
}

Answer RegisterAnswer(int status) {
    if (status == 200 || status == 201) return Answer::Done;
    if (status == 403) return Answer::Denied;
    if (status == 400) return Answer::Refused;  // a name or ID the service won't take
    return Answer::Retry;
}

Answer SubmitAnswer(int status, std::string_view reason) {
    if (status == 201 || status == 200) return Answer::Done;
    if (status == 409) return Answer::AlreadyThere;
    if (status == 422 && reason == kVersionClosed) return Answer::Closed;
    if (status == 400 || status == 422) return Answer::Refused;
    if (status == 404) return Answer::NotRegistered;
    if (status == 403) return Answer::Denied;
    return Answer::Retry;
}

std::string Reason(std::string_view body) {
    const json j = json::parse(body, nullptr, false);
    if (!j.is_object()) return {};
    const auto it = j.find("reason");
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

double RetryDelay(int failures) {
    const int n = std::clamp(failures, 1, 16);
    return std::min(600.0, 30.0 * std::pow(2.0, n - 1));
}

std::vector<Tab> Tabs(const EconomyConfig& economy) {
    std::vector<Tab> tabs;
    if (economy.daily.enabled) {
        Tab t;
        t.title = "DAILY";
        t.board = "daily";
        t.today = true;
        t.about = "Today's daily run: the same for everyone, one try.";
        tabs.push_back(std::move(t));
    }
    {
        Tab t;
        t.title = "ONLINE";
        t.board = "runs";
        t.players = 2;
        t.online = 1;
        t.lengths = true;
        t.about = "Online runs for two, by score.";
        tabs.push_back(std::move(t));
    }
    if (economy.daily.enabled) {
        Tab t;
        t.title = "DAILY FOR TWO";
        t.board = "runs";
        t.today = true;
        t.players = 2;
        t.online = 1;
        t.coop_daily = true;
        t.about = "Today's DAILY FOR TWO: the same pair for everyone, one try a pair.";
        tabs.push_back(std::move(t));
    }
    if (economy.ladder.enabled) {
        for (const auto& length : economy.ladder.lengths) {
            Tab t;
            std::string title = length.name.empty() ? length.id : length.name;
            for (char& c : title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            t.title = title;
            t.board = "runs";
            t.length = length.id;
            t.players = 1;
            t.endless = 0;
            t.about = "Solo runs of " + std::to_string(length.arenas) + " arenas, by score.";
            tabs.push_back(std::move(t));
        }
        if (!economy.ladder.endless.id.empty()) {
            Tab t;
            std::string title = economy.ladder.endless.name.empty() ? std::string("Endless") : economy.ladder.endless.name;
            for (char& c : title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            t.title = title;
            t.board = "runs";
            t.players = 1;
            t.endless = 1;
            t.about = "Solo endless runs, by score.";
            tabs.push_back(std::move(t));
        }
    }
    {
        Tab t;
        t.title = "SPLIT SCREEN";
        t.board = "runs";
        t.players = 2;
        t.online = 0;
        t.lengths = true;
        t.about = "Split-screen runs for two, by score.";
        tabs.push_back(std::move(t));
    }
    if (economy.style.enabled) {
        Tab t;
        t.title = "STYLE";
        t.board = "style";
        t.players = 1;
        t.about = "Style runs, by style points.";
        tabs.push_back(std::move(t));
    }
    for (int players : {3,4}) {
        Tab t;
        t.title = "ONLINE " + std::to_string(players) + "P";
        t.board = "runs";
        t.players = players;
        t.online = 1;
        t.lengths = true;
        t.about = "Best runs by player. Teammates appear as their records arrive.";
        tabs.push_back(std::move(t));
    }
    return tabs;
}

std::vector<LengthChip> LengthChips(const EconomyConfig& economy) {
    std::vector<LengthChip> chips;
    chips.push_back({"ALL LENGTHS", "", -1});
    if (!economy.ladder.enabled) return chips;
    const auto upper = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    };
    for (const auto& length : economy.ladder.lengths) chips.push_back({upper(length.name.empty() ? length.id : length.name), length.id, 0});
    if (!economy.ladder.endless.id.empty())
        chips.push_back({upper(economy.ladder.endless.name.empty() ? std::string("Endless") : economy.ladder.endless.name), "", 1});
    return chips;
}

int LengthChipFor(const std::vector<LengthChip>& chips, const RunReceipt& record) {
    for (std::size_t i = 1; i < chips.size(); ++i) {
        if (record.endless ? chips[i].endless == 1 : chips[i].endless == 0 && chips[i].length == record.length_id) return static_cast<int>(i);
    }
    return 0;
}

int TabFor(const std::vector<Tab>& tabs, const RunReceipt& record) {
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const Tab& t = tabs[i];
        if (t.board != record.board) continue;
        if (t.players > 0 && t.players != record.players) continue;
        if ((t.online == 1 && !record.online) || (t.online == 0 && record.online)) continue;
        if (t.coop_daily != !record.coop_day.empty()) continue;
        if (t.endless == 1 && !record.endless) continue;
        if (t.endless == 0 && record.endless) continue;
        if (!t.length.empty() && t.length != record.length_id) continue;
        return static_cast<int>(i);
    }
    return -1;
}

std::string BoardBody(const Tab& tab, std::string_view day, std::string_view player_id, int limit) {
    json j = {{"p_board", tab.board}, {"p_limit", limit}};
    if (tab.today) j["p_day"] = std::string(day);
    if (!tab.length.empty()) j["p_length"] = tab.length;
    if (tab.players > 0) j["p_players"] = tab.players;
    if (tab.endless >= 0) j["p_endless"] = tab.endless == 1;
    if (!player_id.empty()) j["p_player"] = std::string(player_id);
    return j.dump();
}

std::optional<Page> ParsePage(std::string_view body) {
    const json j = json::parse(body, nullptr, false);
    if (!j.is_array()) return std::nullopt;
    Page page;
    try {
        for (const json& r : j) {
            if (!r.is_object()) return std::nullopt;
            Row row;
            row.place = r.value("place", std::int64_t{0});
            row.player = r.value("player", std::string());
            row.name = r.value("name", std::string());
            row.verified = r.value("verified", false);
            row.character_id = r.value("character", std::string());
            row.skin_id = r.value("skin", std::string());
            row.length_id = r.value("length", std::string());
            row.players = r.value("players", 1);
            if (const auto team = r.find("team"); row.players > 2 && row.players <= 4 && team != r.end() && team->is_array()) {
                for (const auto& member : *team) {
                    if (!member.is_object() || row.team.size() >= static_cast<std::size_t>(row.players-1)) break;
                    row.team.push_back({member.value("name",""),member.value("character",""),member.value("skin","")});
                }
            }
            row.endless = r.value("endless", false);
            row.total = r.value("total", std::int64_t{0});
            row.arenas_cleared = r.value("arenas_cleared", 0);
            row.arena_count = r.value("arena_count", 0);
            row.seconds = r.value("seconds", 0.0);
            row.kills = r.value("kills", std::int64_t{0});
            row.completed = r.value("completed", false);
            row.ranked = row.total;
            if (const auto a = r.find("ascension"); a != r.end() && a->is_number_integer()) row.ascension = std::max(0, a->get<int>());
            if (const auto k = r.find("ranked"); k != r.end() && k->is_number_integer()) row.ranked = k->get<std::int64_t>();
            // board_view3's online pair (2026-12-21): the guest beside the host (null on one player's row).
            if (const auto p = r.find("partner"); p != r.end() && p->is_string()) {
                row.partner = p->get<std::string>();
                const auto text = [&](const char* key) {
                    const auto it = r.find(key);
                    return it != r.end() && it->is_string() ? it->get<std::string>() : std::string();
                };
                row.partner_name = text("partner_name");
                row.partner_character = text("partner_character");
                row.partner_skin = text("partner_skin");
                if (const auto v = r.find("partner_verified"); v != r.end() && v->is_boolean()) row.partner_verified = v->get<bool>();
            }
            // board_view4's (2026-12-24): Enhanced Movement in the run's game.
            if (const auto em = r.find("em"); em != r.end() && em->is_boolean()) row.em = em->get<bool>();
            // board_view5's (2026-12-24): online, and how much of the pair is there.
            if (const auto on = r.find("online"); on != r.end() && on->is_boolean()) row.online = on->get<bool>();
            if (const auto ps = r.find("pair_state"); ps != r.end() && ps->is_string()) row.pair_state = ps->get<std::string>();
            // board_view's: the run, its hits, perks, version, when it was posted and its arenas.
            if (const auto run = r.find("run"); run != r.end() && run->is_number_integer()) row.run = run->get<std::int64_t>();
            if (const auto id = r.find("run_id"); id != r.end() && id->is_string()) row.run_id = id->get<std::string>();
            if (const auto hits = r.find("hits"); hits != r.end() && hits->is_number_integer()) row.hits = hits->get<std::int64_t>();
            if (const auto v = r.find("version"); v != r.end() && v->is_string()) row.version = v->get<std::string>();
            if (const auto at = r.find("created_at"); at != r.end() && at->is_string()) row.posted = PostedText(at->get<std::string>());
            if (const auto perks = r.find("perks"); perks != r.end() && perks->is_array()) {
                for (const json& p : *perks) {
                    if (p.is_string()) row.perks.push_back(p.get<std::string>());
                }
            }
            if (const auto arenas = r.find("arenas"); arenas != r.end() && arenas->is_array()) {
                for (const json& a : *arenas) {
                    if (!a.is_object()) continue;
                    RowArena arena;
                    arena.n = a.value("n", 0);
                    arena.map = a.value("map", std::string());
                    arena.boss = a.value("boss", false);
                    arena.score = a.value("score", std::int64_t{0});
                    arena.seconds = a.value("seconds", 0.0);
                    arena.kills = a.value("kills", std::int64_t{0});
                    arena.hits = a.value("hits", std::int64_t{0});
                    arena.cleared = a.value("cleared", false);
                    arena.redo = a.value("redo", false);
                    row.arenas.push_back(std::move(arena));
                }
            }
            page.entries = std::max(page.entries, r.value("entries", std::int64_t{0}));
            page.rows.push_back(std::move(row));
        }
    } catch (const json::exception&) {
        return std::nullopt;
    }
    std::stable_sort(page.rows.begin(), page.rows.end(), [](const Row& a, const Row& b) { return a.place < b.place; });
    return page;
}

const char* PeriodId(Period period) {
    switch (period) {
        case Period::Today: return "today";
        case Period::Week: return "week";
        case Period::All: break;
    }
    return "all";
}

std::string PeriodTitle(Period period) {
    switch (period) {
        case Period::Today: return "TODAY";
        case Period::Week: return "THIS WEEK";
        case Period::All: break;
    }
    return "ALL TIME";
}

std::string PeriodWords(Period period) {
    switch (period) {
        case Period::Today: return "today";
        case Period::Week: return "this week";
        case Period::All: break;
    }
    return "all time";
}

Period NextPeriod(Period period) {
    switch (period) {
        case Period::Today: return Period::Week;
        case Period::Week: return Period::All;
        case Period::All: break;
    }
    return Period::Today;
}

std::string EmSideTitle(EmSide side) {
    switch (side) {
        case EmSide::Without: return "WITHOUT EM";
        case EmSide::With: return "WITH EM";
        case EmSide::All: break;
    }
    return "ALL";
}

EmSide NextEmSide(EmSide side) {
    switch (side) {
        case EmSide::All: return EmSide::Without;
        case EmSide::Without: return EmSide::With;
        case EmSide::With: break;
    }
    return EmSide::All;
}

std::string ViewBody(const Tab& tab, Period period, std::string_view character, std::string_view day, std::string_view player_id,
                     int limit, int around, EmSide em, const LengthChip* length) {
    json j = {{"p_board", tab.board}, {"p_period", PeriodId(period)}, {"p_limit", limit}};
    if (!day.empty()) j["p_day"] = std::string(day);
    if (!tab.length.empty()) j["p_length"] = tab.length;
    if (tab.players > 0) j["p_players"] = tab.players;
    if (tab.endless >= 0) j["p_endless"] = tab.endless == 1;
    if (tab.lengths && length != nullptr) {
        if (!length->length.empty()) j["p_length"] = length->length;
        if (length->endless >= 0) j["p_endless"] = length->endless == 1;
    }
    if (tab.online >= 0) j["p_online"] = tab.online == 1;
    if (tab.coop_daily && !day.empty()) j["p_coop_day"] = std::string(day);
    if (!character.empty()) j["p_character"] = std::string(character);
    if (!player_id.empty()) j["p_player"] = std::string(player_id);
    if (around > 0) j["p_around"] = around;
    if (em != EmSide::All) j["p_em"] = em == EmSide::With;
    return j.dump();
}

std::string ReportBody(const Identity& who, std::int64_t run, std::string_view reason) {
    return json{{"id", who.id}, {"secret", who.secret}, {"run", run}, {"reason", std::string(reason)}}.dump();
}

Report ReportAnswer(int status) {
    if (status == 200 || status == 201) return Report::Sent;
    if (status == 409) return Report::Already;
    if (status == 404) return Report::NotJoined;
    if (status == 400 || status == 403 || status == 410 || status == 422) return Report::Refused;
    return Report::Retry;
}

const Row* Mine(const Page& page, std::string_view me) {
    if (me.empty()) return nullptr;
    for (const Row& r : page.rows) {
        if (r.Played(me)) return &r;  // an online pair's partner too (2026-12-21)
    }
    return nullptr;
}

int TopPercent(std::int64_t place, std::int64_t entries) {
    if (place <= 0 || entries <= 0) return 0;
    const std::int64_t p = std::min(place, entries);
    return static_cast<int>(std::clamp<std::int64_t>((p * 100 + entries - 1) / entries, 1, 100));
}

std::string Ordinal(std::int64_t n) {
    const std::int64_t tens = n % 100;
    const char* suffix = "th";
    if (tens < 11 || tens > 13) {
        switch (n % 10) {
            case 1: suffix = "st"; break;
            case 2: suffix = "nd"; break;
            case 3: suffix = "rd"; break;
            default: break;
        }
    }
    return std::to_string(n) + suffix;
}

std::optional<Chase> NextUp(const Page& page, const Row& mine) {
    const Row* above = nullptr;
    for (const Row& r : page.rows) {
        if (r.place < mine.place && (above == nullptr || r.place > above->place)) above = &r;
    }
    if (above == nullptr) return std::nullopt;
    // The place just above may be shared (a tie: places 2, 2, 4): it is the next one up when its rows fill the places
    // between, else the page skips some (the top ten, then the player's own far below).
    std::int64_t tied = 0;
    for (const Row& r : page.rows) tied += r.place == above->place ? 1 : 0;
    if (above->place + tied < mine.place) return std::nullopt;
    Chase c;
    c.place = above->place;
    c.points = std::max<std::int64_t>(0, above->ranked - mine.ranked);
    return c;
}

std::vector<const Row*> Around(const Page& page, std::int64_t place, int each) {
    std::vector<const Row*> out;
    for (const Row& r : page.rows) {
        if (r.place >= place - each && r.place <= place + each) out.push_back(&r);
    }
    return out;
}

std::string PostedText(std::string_view at) {
    // "YYYY-MM-DDTHH:MM..." (or a space for the T).
    if (at.size() < 16 || at[4] != '-' || at[7] != '-' || (at[10] != 'T' && at[10] != ' ') || at[13] != ':') return {};
    const auto num = [&](std::size_t from, std::size_t n) {
        int v = 0;
        for (std::size_t i = from; i < from + n; ++i) {
            if (at[i] < '0' || at[i] > '9') return -1;
            v = v * 10 + (at[i] - '0');
        }
        return v;
    };
    const int month = num(5, 2), day = num(8, 2), hour = num(11, 2), minute = num(14, 2);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59) return {};
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char text[32];
    std::snprintf(text, sizeof(text), "%d %s, %02d.%02d UTC", day, kMonths[month - 1], hour, minute);
    return text;
}

}  // namespace rm::leaderboard
