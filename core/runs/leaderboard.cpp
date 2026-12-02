// The online leaderboards' client side (rm/leaderboard.h).
#include "rm/leaderboard.h"
#include "rm/receipt.h"

#include <algorithm>
#include <cctype>
#include <cmath>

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
            t.by_arenas = true;
            t.about = "Solo endless runs, by arenas cleared, then score.";
            tabs.push_back(std::move(t));
        }
    }
    {
        Tab t;
        t.title = "CO-OP";
        t.board = "runs";
        t.players = 2;
        t.by_arenas = true;
        t.about = "Two-player runs (split screen or online), by arenas\ncleared, then score.";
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
    return tabs;
}

int TabFor(const std::vector<Tab>& tabs, const RunReceipt& record) {
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const Tab& t = tabs[i];
        if (t.board != record.board) continue;
        if (t.players > 0 && t.players != record.players) continue;
        if (t.endless == 1 && !record.endless) continue;
        if (t.endless == 0 && record.endless) continue;
        if (!t.length.empty() && t.length != record.length_id) continue;
        return static_cast<int>(i);
    }
    return -1;
}

std::string BoardBody(const Tab& tab, std::string_view day, std::string_view player_id, int limit) {
    json j = {{"p_board", tab.board}, {"p_by_arenas", tab.by_arenas}, {"p_limit", limit}};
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
            row.endless = r.value("endless", false);
            row.total = r.value("total", std::int64_t{0});
            row.arenas_cleared = r.value("arenas_cleared", 0);
            row.arena_count = r.value("arena_count", 0);
            row.seconds = r.value("seconds", 0.0);
            row.kills = r.value("kills", std::int64_t{0});
            row.completed = r.value("completed", false);
            page.entries = std::max(page.entries, r.value("entries", std::int64_t{0}));
            page.rows.push_back(std::move(row));
        }
    } catch (const json::exception&) {
        return std::nullopt;
    }
    std::stable_sort(page.rows.begin(), page.rows.end(), [](const Row& a, const Row& b) { return a.place < b.place; });
    return page;
}

}  // namespace rm::leaderboard
