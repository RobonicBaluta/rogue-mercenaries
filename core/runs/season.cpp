// The Season Shop's client side (rm/season.h).
#include "rm/season.h"
#include "rm/leaderboard.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include <nlohmann/json.hpp>
#include <qrcodegen.hpp>

namespace rm::season {

using json = nlohmann::json;

namespace {

bool HexColour(const json& j, std::uint32_t* out) {
    if (!j.is_string()) return false;
    const std::string s = j.get<std::string>();
    if (s.size() != 7 || s[0] != '#') return false;
    std::uint32_t v = 0;
    for (std::size_t i = 1; i < 7; ++i) {
        const char c = s[i];
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d < 0) return false;
        v = (v << 4) | static_cast<std::uint32_t>(d);
    }
    *out = v;
    return true;
}

bool IdChar(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

bool ItemId(std::string_view s) {
    return !s.empty() && s.size() <= 32 && std::all_of(s.begin(), s.end(), IdChar);
}

bool TagText(std::string_view s) {
    if (s.size() != 8 || s.substr(0, 3) != "RM-") return false;
    return std::all_of(s.begin() + 3, s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'); });
}

std::string Str(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::int64_t Int(const json& j, const char* key) {
    const auto it = j.find(key);
    if (it == j.end()) return 0;
    if (it->is_number_integer()) return it->get<std::int64_t>();
    if (it->is_number()) return static_cast<std::int64_t>(std::llround(it->get<double>()));
    if (it->is_string()) {  // Postgres bigint through PostgREST can arrive as text
        const std::string s = it->get<std::string>();
        char* end = nullptr;
        const long long v = std::strtoll(s.c_str(), &end, 10);
        return end && *end == '\0' ? static_cast<std::int64_t>(v) : 0;
    }
    return 0;
}

bool Bool(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

std::vector<int> Ints(const json& j, const char* key) {
    std::vector<int> out;
    const auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const json& v : *it)
        if (v.is_number_integer()) out.push_back(v.get<int>());
    return out;
}

std::string Base(const leaderboard::Identity& who, std::string_view action, json extra = json::object()) {
    extra["id"] = who.id;
    extra["secret"] = who.secret;
    extra["action"] = std::string(action);
    return extra.dump();
}

// Days since 1970-01-01 of a civil date (Howard Hinnant's algorithm).
std::int64_t DaysFromCivil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

// Seconds since the epoch of "YYYY-MM-DDTHH:MM:SS..." (a space for the T, any fraction or zone after it ignored: the
// service answers in UTC).
bool Seconds(std::string_view iso, std::int64_t* out) {
    // The digits at `at` (`n` of them), or -1.
    const auto digits = [&](std::size_t at, std::size_t n) {
        if (at + n > iso.size()) return -1;
        int v = 0;
        for (std::size_t i = at; i < at + n; ++i) {
            if (iso[i] < '0' || iso[i] > '9') return -1;
            v = v * 10 + (iso[i] - '0');
        }
        return v;
    };
    const int y = digits(0, 4), mo = digits(5, 2), d = digits(8, 2);
    if (y < 0 || mo < 1 || mo > 12 || d < 1 || d > 31 || iso[4] != '-' || iso[7] != '-') return false;
    int h = digits(11, 2), mi = digits(14, 2), s = digits(17, 2);
    if (h < 0 || mi < 0 || s < 0 || iso[13] != ':' || iso[16] != ':') h = mi = s = 0;  // a date alone: its midnight
    *out = DaysFromCivil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d)) * 86400 + h * 3600 + mi * 60 + s;
    return true;
}

Look ReadLook(const json& r) {
    Look look;
    look.plate = Str(r, "plate");
    look.title = Str(r, "title");
    look.badge = Str(r, "badge");
    look.colour = Str(r, "colour");
    look.tier = Str(r, "tier");
    look.seasons = Ints(r, "seasons");
    look.summits = Ints(r, "summits");
    // The gun finishes worn: {gun: item} (the Season Shop Rework's), by gun.
    if (const auto f = r.find("finishes"); f != r.end() && f->is_object())
        for (const auto& [gun, item] : f->items())
            if (item.is_string() && ItemId(item.get<std::string>())) look.finishes.push_back(item.get<std::string>());
    return look;
}

bool GunIdText(std::string_view s) {
    return !s.empty() && s.size() <= 8 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}

const char* const kMonths[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

}  // namespace

const char* KindName(Kind kind) {
    switch (kind) {
        case Kind::Plate: return "plate";
        case Kind::Title: return "title";
        case Kind::Badge: return "badge";
        case Kind::Colour: return "colour";
        case Kind::Album: return "album";
        case Kind::Set: return "set";
        case Kind::Finish: return "finish";
    }
    return "badge";
}

const char* KindLabel(Kind kind) {
    switch (kind) {
        case Kind::Plate: return "PLATE";
        case Kind::Title: return "TITLE";
        case Kind::Badge: return "BADGE";
        case Kind::Colour: return "NAME COLOUR";
        case Kind::Album: return "ALBUM";
        case Kind::Set: return "SUMMIT SET";
        case Kind::Finish: return "GUN FINISH";
    }
    return "BADGE";
}

std::optional<Kind> KindOf(std::string_view name) {
    for (const Kind k : {Kind::Plate, Kind::Title, Kind::Badge, Kind::Colour, Kind::Album, Kind::Set, Kind::Finish})
        if (name == KindName(k)) return k;
    return std::nullopt;
}

const Item* Catalogue::Find(std::string_view id) const {
    for (const Item& item : items)
        if (item.id == id) return &item;
    return nullptr;
}

const GunDef* Catalogue::FindGun(std::string_view id) const {
    for (const GunDef& gun : guns)
        if (gun.id == id) return &gun;
    return nullptr;
}

const GunDef* Catalogue::GunOfItem(std::uint32_t game_item) const {
    for (const GunDef& gun : guns)
        if (gun.item == game_item) return &gun;
    return nullptr;
}

const FinishDef* Catalogue::FindFinish(std::string_view id) const {
    for (const FinishDef& f : finishes)
        if (f.id == id) return &f;
    return nullptr;
}

const Tier* Catalogue::FindTier(std::string_view id) const {
    for (const Tier& tier : tiers)
        if (tier.id == id) return &tier;
    return nullptr;
}

const SeasonDef* Catalogue::FindSeason(int id) const {
    for (const SeasonDef& s : seasons)
        if (s.id == id) return &s;
    return nullptr;
}

namespace {
std::optional<Catalogue> LoadCatalogueChecked(std::string_view json_text, std::string* error);
}  // namespace

std::optional<Catalogue> LoadCatalogue(std::string_view json_text, std::string* error) {
    // nlohmann's value() throws on a key of the wrong type ("gifts_per_day": "3"): a broken file is refused, the game goes on.
    try {
        return LoadCatalogueChecked(json_text, error);
    } catch (const std::exception& e) {
        if (error) *error = std::string("season.json: ") + e.what();
        return std::nullopt;
    }
}

namespace {
std::optional<Catalogue> LoadCatalogueChecked(std::string_view json_text, std::string* error) {
    auto fail = [&](std::string why) -> std::optional<Catalogue> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    const json j = json::parse(json_text, nullptr, false, true);
    if (!j.is_object()) return fail("season.json: not a JSON object");
    if (j.value("schema", 0) != 1) return fail("season.json: schema is not 1");
    Catalogue c;
    c.currency = j.value("currency", std::string("BOUNTY"));
    if (const auto r = j.find("rules"); r != j.end() && r->is_object()) {
        c.rules.day_full = r->value("day_full", c.rules.day_full);
        c.rules.past_day_full = r->value("past_day_full", c.rules.past_day_full);
        c.rules.review_run = r->value("review_run", c.rules.review_run);
        c.rules.review_day = r->value("review_day", c.rules.review_day);
        c.rules.daily_first_mult = r->value("daily_first_mult", c.rules.daily_first_mult);
        c.rules.online_mult = r->value("online_mult", c.rules.online_mult);
        c.rules.gifts_per_day = r->value("gifts_per_day", c.rules.gifts_per_day);
    }
    try {
        for (const json& t : j.at("tiers")) {
            Tier tier;
            tier.id = t.at("id").get<std::string>();
            tier.name = t.at("name").get<std::string>();
            tier.eur = t.at("eur").get<int>();
            for (const json& col : t.at("colors")) {
                std::uint32_t v = 0;
                if (!HexColour(col, &v)) return fail("season.json: tier " + tier.id + " has a colour that is not #rrggbb");
                tier.colors.push_back(v);
            }
            if (tier.colors.size() != 3) return fail("season.json: tier " + tier.id + " needs three colours");
            if (!c.tiers.empty() && tier.eur <= c.tiers.back().eur) return fail("season.json: tiers must go up in eur");
            c.tiers.push_back(std::move(tier));
        }
        for (const json& s : j.at("seasons")) {
            SeasonDef def;
            def.id = s.at("id").get<int>();
            def.name = s.at("name").get<std::string>();
            def.year = s.value("year", 0);
            def.ends = s.value("ends", std::string());
            std::int64_t secs = 0;
            if (!Seconds(def.ends, &secs)) return fail("season.json: season " + std::to_string(def.id) + " has no ends date");
            c.seasons.push_back(std::move(def));
        }
        // The guns finishes are for, and the finishes' looks (the Season Shop Rework's; an older file has none).
        if (const auto gs = j.find("guns"); gs != j.end() && gs->is_array())
            for (const json& g : *gs) {
                GunDef gun;
                gun.id = g.at("id").get<std::string>();
                if (!GunIdText(gun.id) || c.FindGun(gun.id)) return fail("season.json: bad or repeated gun id \"" + gun.id + "\"");
                gun.name = g.at("name").get<std::string>();
                const std::string item = g.at("item").get<std::string>();
                char* end = nullptr;
                const unsigned long v = std::strtoul(item.c_str(), &end, 16);
                if (item.size() != 6 || item.rfind("0x01", 0) != 0 || !end || *end != '\0') return fail("season.json: gun " + gun.id + " has a bad item");
                gun.item = static_cast<std::uint32_t>(v);
                gun.model = g.at("model").get<std::string>();
                if (gunfinish::GameArchiveName(gun.model).empty()) return fail("season.json: gun " + gun.id + " has a bad model");
                c.guns.push_back(std::move(gun));
            }
        if (const auto fs = j.find("finishes"); fs != j.end() && fs->is_array())
            for (const json& f : *fs) {
                FinishDef def;
                def.id = f.at("id").get<std::string>();
                // At most 10 (a model's finish folder "f" + "wp02" + this fits 16 characters: rm::gunfinish::FinishId).
                if (def.id.empty() || def.id.size() > 10 ||
                    !std::all_of(def.id.begin(), def.id.end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'); }) ||
                    c.FindFinish(def.id))
                    return fail("season.json: bad or repeated finish look \"" + def.id + "\"");
                def.name = f.at("name").get<std::string>();
                const auto pattern = gunfinish::PatternOf(f.at("pattern").get<std::string>());
                if (!pattern) return fail("season.json: finish look " + def.id + " has an unknown pattern");
                def.paint.pattern = *pattern;
                def.paint.scale = f.value("scale", 5.0f);
                def.paint.shine = f.value("shine", 1.0f);
                def.paint.seed = gunfinish::Seed(def.id);
                for (const json& stop : f.at("ramp")) {
                    std::uint32_t rgb = 0;
                    if (!stop.is_array() || stop.size() != 2 || !stop[0].is_number() || !HexColour(stop[1], &rgb))
                        return fail("season.json: finish look " + def.id + " has a bad ramp stop");
                    const float at = stop[0].get<float>();
                    if (at < 0.0f || at > 1.0f || (!def.paint.ramp.empty() && at < def.paint.ramp.back().at))
                        return fail("season.json: finish look " + def.id + "'s ramp must go up from 0 to 1");
                    def.paint.ramp.push_back({at, rgb});
                }
                if (def.paint.ramp.empty()) return fail("season.json: finish look " + def.id + " has no ramp");
                if (def.paint.scale <= 0.0f || def.paint.shine <= 0.0f) return fail("season.json: finish look " + def.id + " needs a scale and a shine above 0");
                if (!HexColour(f.at("menu"), &def.menu)) return fail("season.json: finish look " + def.id + " has a bad menu colour");
                c.finishes.push_back(std::move(def));
            }
        std::set<std::string> ids;
        for (const json& it : j.at("items")) {
            Item item;
            item.id = it.at("id").get<std::string>();
            if (!ItemId(item.id)) return fail("season.json: bad item id \"" + item.id + "\" (a-z, 0-9, - and at most 32)");
            if (!ids.insert(item.id).second) return fail("season.json: item " + item.id + " is listed twice");
            item.season = it.at("season").get<int>();
            if (!c.FindSeason(item.season)) return fail("season.json: item " + item.id + " is in no listed season");
            const auto kind = KindOf(it.at("kind").get<std::string>());
            if (!kind) return fail("season.json: item " + item.id + " has an unknown kind");
            item.kind = *kind;
            item.name = it.at("name").get<std::string>();
            item.hidden = it.value("hidden", false);
            item.price = it.value("price", std::int64_t{0});
            if (!item.hidden && item.price <= 0) return fail("season.json: item " + item.id + " has no price");
            item.about = it.value("about", std::string());
            item.shine = it.value("shine", false);
            item.picture = it.value("picture", std::string());
            if (!item.picture.empty() && item.kind != Kind::Plate && item.kind != Kind::Badge)
                return fail("season.json: item " + item.id + " has a picture, but only a plate (a banner) or a badge (an emblem) can");
            if (const auto metal = it.find("metal"); metal != it.end()) {
                const std::string m = metal->get<std::string>();
                item.metal = m == "bronze" ? 1 : m == "silver" ? 2 : m == "gold" ? 3 : m == "platinum" ? 4 : -1;
                if (item.metal < 0) return fail("season.json: item " + item.id + " has an unknown metal");
            }
            item.from = it.value("from", std::string());
            std::int64_t fromSecs = 0;
            if (!item.from.empty() && !Seconds(item.from, &fromSecs)) return fail("season.json: item " + item.id + " has a bad from date");
            if (const auto earn = it.find("earn"); earn != it.end()) {
                if (!item.hidden) return fail("season.json: item " + item.id + " is earned, so it must be hidden");
                item.earn_boss = earn->at("boss").get<std::string>();
                item.earn_ascension = earn->value("ascension", 0);
            }
            switch (item.kind) {
                case Kind::Plate: {
                    item.style = it.value("style", std::string("gradient"));
                    if (item.style != "gradient" && item.style != "stripes") return fail("season.json: plate " + item.id + " has an unknown style");
                    for (const json& col : it.at("colors")) {
                        std::uint32_t v = 0;
                        if (!HexColour(col, &v)) return fail("season.json: plate " + item.id + " has a colour that is not #rrggbb");
                        item.colors.push_back(v);
                    }
                    if (item.colors.size() < 2) return fail("season.json: plate " + item.id + " needs two colours or more");
                    if (it.contains("line") && !HexColour(it["line"], &item.line)) return fail("season.json: plate " + item.id + " has a bad line");
                    if (it.contains("ink") && !HexColour(it["ink"], &item.ink)) return fail("season.json: plate " + item.id + " has a bad ink");
                    break;
                }
                case Kind::Title:
                    item.text = it.at("text").get<std::string>();
                    if (item.text.empty() || item.text.size() > 24) return fail("season.json: title " + item.id + " needs 1 to 24 characters");
                    break;
                case Kind::Badge:
                    item.icon = it.at("icon").get<std::string>();
                    if (!HexColour(it.at("tint"), &item.tint)) return fail("season.json: badge " + item.id + " has a bad tint");
                    break;
                case Kind::Colour:
                    if (!HexColour(it.at("color"), &item.color) || !HexColour(it.at("glow"), &item.glow))
                        return fail("season.json: colour " + item.id + " needs color and glow as #rrggbb");
                    break;
                case Kind::Album:
                    item.album = it.at("album").get<std::string>();
                    break;
                case Kind::Set:
                    for (const json& g : it.at("grants")) item.grants.push_back(g.get<std::string>());
                    if (item.grants.empty()) return fail("season.json: set " + item.id + " grants nothing");
                    break;
                case Kind::Finish:
                    item.gun = it.at("gun").get<std::string>();
                    item.finish = it.at("finish").get<std::string>();
                    if (!c.FindGun(item.gun)) return fail("season.json: finish " + item.id + " is for a gun that isn't listed");
                    if (!c.FindFinish(item.finish)) return fail("season.json: finish " + item.id + " has a look that isn't listed");
                    break;
            }
            c.items.push_back(std::move(item));
        }
    } catch (const json::exception& e) {
        return fail(std::string("season.json: ") + e.what());
    }
    for (const Item& item : c.items) {
        if (item.kind != Kind::Set) continue;
        for (const std::string& g : item.grants) {
            const Item* given = c.Find(g);
            if (!given) return fail("season.json: set " + item.id + " grants " + g + ", which isn't listed");
            if (!given->hidden || given->kind == Kind::Set) return fail("season.json: set " + item.id + " grants " + g + ", which must be a hidden item");
        }
    }
    return c;
}
}  // namespace

bool State::Owns(std::string_view item) const {
    return std::any_of(owned.begin(), owned.end(), [&](const Owned& o) { return o.item == item; });
}

bool ParseState(std::string_view body, State* out, std::string* error) {
    const json j = json::parse(body, nullptr, false);
    if (!j.is_object()) {
        if (error) *error = "not a JSON object";
        return false;
    }
    State s;
    try {
        if (const auto it = j.find("season"); it != j.end() && it->is_object()) {
            s.in_season = true;
            s.season_id = static_cast<int>(Int(*it, "id"));
            s.season_name = Str(*it, "name");
            s.season_year = static_cast<int>(Int(*it, "year"));
            s.ends_at = Str(*it, "ends_at");
            s.test = Bool(*it, "test");
        }
        s.tag = Str(j, "tag");
        if (!s.tag.empty() && !TagText(s.tag)) s.tag.clear();
        s.linked = Bool(j, "linked");
        if (const auto w = j.find("wallet"); w != j.end() && w->is_object()) {
            s.balance = Int(*w, "balance");
            s.earned = Int(*w, "earned");
            s.lifetime = Int(*w, "lifetime");
            s.held = Int(*w, "held");
            s.today = Int(*w, "today");
            s.day_full = Int(*w, "day_full");
        }
        if (const auto t = j.find("tier"); t != j.end() && t->is_object()) {
            s.tier = Str(*t, "id");
            s.tier_name = Str(*t, "name");
            s.tier_eur = static_cast<int>(Int(*t, "eur"));
            s.next_tier = Str(*t, "next_id");
            s.next_eur = static_cast<int>(Int(*t, "next_eur"));
        }
        if (const auto l = j.find("look"); l != j.end() && l->is_object()) s.look = ReadLook(*l);
        s.look.tier = s.tier;
        if (const auto l = j.find("pc"); l != j.end() && l->is_object()) s.pc = PcSlots(ReadLook(*l));
        if (const auto o = j.find("owned"); o != j.end() && o->is_array())
            for (const json& r : *o) {
                if (!r.is_object()) continue;
                s.owned.push_back({Str(r, "item"), static_cast<int>(Int(r, "season")), Str(r, "via")});
            }
        if (const auto sh = j.find("shop"); sh != j.end() && sh->is_array())
            for (const json& r : *sh) {
                if (!r.is_object()) continue;
                const auto kind = KindOf(Str(r, "kind"));
                if (!kind) continue;
                ShopRow row{Str(r, "item"), *kind, Str(r, "name"), Int(r, "price"), static_cast<int>(Int(r, "season")),
                            static_cast<int>(Int(r, "sort"))};
                row.gun = Str(r, "gun");
                row.finish = Str(r, "finish");
                row.from = Str(r, "from");
                s.shop.push_back(std::move(row));
            }
        std::stable_sort(s.shop.begin(), s.shop.end(), [](const ShopRow& a, const ShopRow& b) { return a.sort < b.sort; });
        if (const auto c = j.find("contracts"); c != j.end() && c->is_object()) {
            s.week = Str(*c, "week");
            s.week_ends = Str(*c, "ends_at");
            if (const auto g = c->find("goals"); g != c->end() && g->is_array())
                for (const json& r : *g) {
                    if (!r.is_object()) continue;
                    Goal goal;
                    goal.slot = static_cast<int>(Int(r, "slot"));
                    goal.tier = Str(r, "tier");
                    goal.text = Str(r, "text");
                    goal.target = Int(r, "target");
                    goal.progress = Int(r, "progress");
                    goal.done = Bool(r, "done");
                    goal.reward = Int(r, "reward");
                    s.goals.push_back(std::move(goal));
                }
        }
        s.gifts_left = static_cast<int>(Int(j, "gifts_left"));
    } catch (const json::exception& e) {
        if (error) *error = e.what();
        return false;
    }
    *out = std::move(s);
    return true;
}

std::string StateBody(const leaderboard::Identity& who, std::string_view claims_json) {
    json extra = json::object();
    if (!claims_json.empty()) {
        json claims = json::parse(claims_json, nullptr, false);
        if (claims.is_object() && !claims.empty()) extra["claims"] = std::move(claims);
    }
    return Base(who, "state", std::move(extra));
}

std::string BuyBody(const leaderboard::Identity& who, std::string_view item) {
    return Base(who, "buy", json{{"item", std::string(item)}});
}

std::string EquipBody(const leaderboard::Identity& who, Kind slot, std::string_view item) {
    json extra{{"slot", KindName(slot)}};
    extra["item"] = item.empty() ? json(nullptr) : json(std::string(item));
    return Base(who, "equip", std::move(extra));
}

std::string EquipFinishBody(const leaderboard::Identity& who, std::string_view gun, std::string_view item) {
    json extra{{"slot", "finish"}, {"gun", std::string(gun)}};
    extra["item"] = item.empty() ? json(nullptr) : json(std::string(item));
    return Base(who, "equip", std::move(extra));
}

std::string GiftBody(const leaderboard::Identity& who, std::string_view item, std::string_view to_player) {
    return Base(who, "gift", json{{"item", std::string(item)}, {"to_player", std::string(to_player)}});
}

std::string LinkBody(const leaderboard::Identity& who) { return Base(who, "link"); }

Look PcSlots(const Look& look) {
    Look out;
    out.plate = look.plate;
    out.title = look.title;
    out.badge = look.badge;
    out.colour = look.colour;
    return out;
}

std::string WearPcBody(const leaderboard::Identity& who, const Look& look, std::string_view claims_json) {
    json worn = json::object();
    if (!look.plate.empty()) worn["plate"] = look.plate;
    if (!look.title.empty()) worn["title"] = look.title;
    if (!look.badge.empty()) worn["badge"] = look.badge;
    if (!look.colour.empty()) worn["colour"] = look.colour;
    json extra{{"look", std::move(worn)}};
    if (!claims_json.empty()) {
        json claims = json::parse(claims_json, nullptr, false);
        if (claims.is_object() && !claims.empty()) extra["claims"] = std::move(claims);
    }
    return Base(who, "wear_pc", std::move(extra));
}

std::optional<PcWorn> ParseWearPc(std::string_view body) {
    const json j = json::parse(body, nullptr, false);
    if (!j.is_object()) return std::nullopt;
    const auto pc = j.find("pc");
    if (pc == j.end() || !pc->is_object()) return std::nullopt;
    PcWorn out;
    out.pc = PcSlots(ReadLook(*pc));
    if (const auto r = j.find("refused"); r != j.end() && r->is_array())
        for (const json& x : *r)
            if (x.is_string()) out.refused.push_back(x.get<std::string>().substr(0, 64));
    return out;
}

std::string LooksBody(const std::vector<std::string>& players) {
    json list = json::array();
    for (const std::string& p : players) {
        if (list.size() >= 100) break;
        if (!p.empty()) list.push_back(p);
    }
    return json{{"p_players", std::move(list)}}.dump();
}

std::string SeasonBoardBody(bool lifetime, std::string_view player, int limit) {
    return SeasonBoardKindBody(lifetime ? "lifetime" : "season", player, limit);
}

std::string SeasonBoardKindBody(std::string_view kind, std::string_view player, int limit) {
    json body{{"p_kind", std::string(kind)}, {"p_limit", limit}};
    body["p_player"] = player.empty() ? json(nullptr) : json(std::string(player));
    return body.dump();
}

std::string ProfileBody(std::string_view player) { return json{{"p_player", std::string(player)}}.dump(); }

Outcome ActionOutcome(int status, std::string_view body) {
    if (status == 200 || status == 201) return Outcome::Done;
    const json j = json::parse(body, nullptr, false);
    const std::string why = j.is_object() ? Str(j, "why") : std::string();
    const std::string reason = j.is_object() ? Str(j, "reason") : std::string();
    switch (status) {
        case 402: return Outcome::NotEnough;
        case 403:
            if (why == "link") return Outcome::NeedLink;
            if (why == "owned" || reason.find("own") != std::string::npos) return Outcome::NotOwned;
            return Outcome::Denied;
        case 404:
            // The server's reason names what is missing: "register first", "no such item", "no such player" or "tag".
            if (reason.find("register") != std::string::npos) return Outcome::NotRegistered;
            if (why == "item" || reason.find("item") != std::string::npos) return Outcome::NotOnSale;
            return Outcome::NoSuchTag;
        case 409: return Outcome::OwnedAlready;
        case 410: return Outcome::NotOnSale;
        case 422: return Outcome::NotGiftable;
        case 425: return Outcome::Soon;  // a later drop, not on sale yet
        case 429: return Outcome::TooManyGifts;
        case 503:
            if (reason.find("season") != std::string::npos) return Outcome::NoSeason;  // it ended under the SHOP
            break;
        default: break;
    }
    if (status == 0 || status >= 500) return Outcome::Retry;
    return Outcome::Failed;
}

std::string OutcomeText(Outcome outcome) {
    switch (outcome) {
        case Outcome::Done: return "";
        case Outcome::NeedLink: return "LINK YOUR STEAM ACCOUNT FIRST (MOD SETTINGS, STEAM LINK)";
        case Outcome::NotEnough: return "NOT ENOUGH BOUNTY YET";
        case Outcome::OwnedAlready: return "ALREADY OWNED";
        case Outcome::NotOnSale: return "NOT ON SALE ANY MORE";
        case Outcome::NoSuchTag: return "THAT PLAYER ISN'T ON THE SEASON YET";
        case Outcome::NotGiftable: return "THIS ONE CAN'T BE GIVEN";
        case Outcome::TooManyGifts: return "NO GIFTS LEFT TODAY";
        case Outcome::NotOwned: return "YOU DON'T OWN THAT";
        case Outcome::NotRegistered: return "POST A RUN TO THE LEADERBOARDS FIRST";
        case Outcome::Denied: return "THE SERVER REFUSED IT";
        case Outcome::NoSeason: return "THE SEASON HAS ENDED";
        case Outcome::Retry: return "THE SERVER DIDN'T ANSWER: TRY AGAIN";
        case Outcome::Failed: return "THAT DIDN'T WORK";
        case Outcome::Soon: return "ON SALE LATER IN THE SEASON";
    }
    return "THAT DIDN'T WORK";
}

std::optional<LinkStart> ParseLink(std::string_view body) {
    const json j = json::parse(body, nullptr, false);
    if (!j.is_object()) return std::nullopt;
    LinkStart s{Str(j, "code"), Str(j, "url"), Str(j, "expires_at")};
    if (s.code.empty() || s.url.rfind("https://", 0) != 0) return std::nullopt;
    return s;
}

std::map<std::string, Look> ParseLooks(std::string_view body) {
    std::map<std::string, Look> out;
    const json j = json::parse(body, nullptr, false);
    if (!j.is_array()) return out;
    for (const json& r : j) {
        if (!r.is_object()) continue;
        const std::string player = Str(r, "player");
        if (!player.empty()) out[player] = ReadLook(r);
    }
    return out;
}

std::vector<BoardRow> ParseSeasonBoard(std::string_view body) {
    std::vector<BoardRow> out;
    const json j = json::parse(body, nullptr, false);
    if (!j.is_array()) return out;
    for (const json& r : j) {
        if (!r.is_object()) continue;
        out.push_back({Int(r, "place"), Str(r, "player"), Str(r, "name"), Int(r, "amount"), Bool(r, "mine")});
    }
    return out;
}

std::optional<ProfileCard> ParseProfileCard(std::string_view body) {
    json j = json::parse(body, nullptr, false);
    if (j.is_array()) {  // a set-returning RPC answers with its one row in an array
        if (j.empty()) return std::nullopt;
        j = j.front();
    }
    if (!j.is_object()) return std::nullopt;
    ProfileCard p;
    p.name = Str(j, "name");
    p.lifetime = Int(j, "lifetime");
    p.earned = Int(j, "earned");
    p.tier = Str(j, "tier");
    p.runs = Int(j, "runs");
    p.since = Str(j, "since");
    p.points = Int(j, "points");
    if (const auto s = j.find("seasons"); s != j.end() && s->is_array())
        for (const json& r : *s) {
            if (!r.is_object()) continue;
            p.seasons.push_back({static_cast<int>(Int(r, "id")), Str(r, "name"), static_cast<int>(Int(r, "year")), Int(r, "earned"),
                                 Bool(r, "summit")});
        }
    return p;
}

std::vector<Supporter> ParseSupporters(std::string_view body) {
    std::vector<Supporter> out;
    const json j = json::parse(body, nullptr, false);
    if (!j.is_array()) return out;
    for (const json& r : j)
        if (r.is_object() && !Str(r, "name").empty()) out.push_back({Str(r, "name"), Str(r, "tier")});
    return out;
}

std::optional<RunPay> ParseRunPay(std::string_view submit_body) {
    const json j = json::parse(submit_body, nullptr, false);
    if (!j.is_object()) return std::nullopt;
    const auto b = j.find("bounty");
    if (b == j.end() || !b->is_object()) return std::nullopt;
    RunPay pay;
    if (const auto h = j.find("held"); h != j.end() && h->is_boolean()) pay.held = h->get<bool>();
    pay.amount = Int(*b, "amount");
    pay.status = Str(*b, "status");
    pay.why = Str(*b, "why");
    if (const auto c = b->find("contracts"); c != b->end() && c->is_array())
        for (const json& g : *c) {
            if (g.is_string()) pay.contracts.push_back(g.get<std::string>());
            else if (g.is_object() && !Str(g, "text").empty()) pay.contracts.push_back(Str(g, "text"));
        }
    if (const auto e = b->find("earned"); e != b->end() && e->is_array())
        for (const json& g : *e)
            if (g.is_object() && !Str(g, "name").empty()) pay.earned.push_back(Str(g, "name"));
    return pay;
}

std::string NoticesBody(const leaderboard::Identity& who) { return json{{"id", who.id}, {"secret", who.secret}}.dump(); }

std::vector<Notice> ParseNotices(std::string_view body) {
    std::vector<Notice> out;
    const json j = json::parse(body, nullptr, false);
    if (!j.is_object()) return out;
    const auto list = j.find("notices");
    if (list == j.end() || !list->is_array()) return out;
    for (const json& e : *list) {
        if (!e.is_object()) continue;
        Notice n{Str(e, "run_id"), Str(e, "state"), Str(e, "why")};
        if (n.run_id.empty() || n.run_id.size() > 64 || (n.state != "held" && n.state != "hidden" && n.state != "approved")) continue;
        if (n.why.size() > 200) n.why.resize(200);
        out.push_back(std::move(n));
        if (out.size() >= 200) break;
    }
    return out;
}

namespace {

// "run_0084" -> 84; -1 for another id.
long RunNumber(const std::string& run_id) {
    if (run_id.rfind("run_", 0) != 0 || run_id.size() < 5 || run_id.size() > 14) return -1;
    const std::string digits = run_id.substr(4);
    if (digits.find_first_not_of("0123456789") != std::string::npos) return -1;
    return std::stol(digits);
}

std::string RunWords(const std::string& run_id) {
    const long n = RunNumber(run_id);
    return n >= 0 ? "run " + std::to_string(n) : run_id;
}

}  // namespace

std::vector<std::string> NoticeTexts(const std::vector<Notice>& fresh) {
    std::vector<std::string> out;
    for (const char* state : {"held", "hidden", "approved"}) {
        std::vector<const Notice*> of;
        for (const Notice& n : fresh) {
            if (n.state == state) of.push_back(&n);
        }
        if (of.size() <= 2) {
            for (const Notice* n : of) out.push_back(NoticeText(*n));
            continue;
        }
        long lo = -1, hi = -1;
        for (const Notice* n : of) {
            const long v = RunNumber(n->run_id);
            if (v < 0) continue;
            lo = lo < 0 ? v : std::min(lo, v);
            hi = std::max(hi, v);
        }
        const std::string span = lo >= 0 && hi > lo ? " (runs " + std::to_string(lo) + " to " + std::to_string(hi) + ")" : "";
        std::string why = of.front()->why;
        if (!why.empty() && why.back() != '.') why += '.';
        const std::string count = std::to_string(of.size());
        if (std::string(state) == "held") {
            out.push_back(count + " of your runs are held for a look" + span + (why.empty() ? std::string(".") : ": " + why));
        } else if (std::string(state) == "hidden") {
            out.push_back(count + " of your runs were taken off the boards" + span + (why.empty() ? std::string(".") : ": " + why));
        } else {
            out.push_back(count + " of your runs are back on the boards after a look" + span + ".");
        }
    }
    return out;
}

std::string NoticeText(const Notice& n) {
    const std::string run = RunWords(n.run_id);
    std::string why = n.why;
    if (!why.empty() && why.back() != '.') why += '.';
    if (n.state == "held") return "Your " + run + " is held for a look" + (why.empty() ? std::string(".") : ": " + why);
    if (n.state == "hidden") return "Your " + run + " was taken off the boards" + (why.empty() ? std::string(".") : ": " + why);
    return "Your " + run + " is back on the boards after a look.";
}

std::string Amount(std::int64_t amount, bool short_form) {
    const bool negative = amount < 0;
    const std::uint64_t v = negative ? static_cast<std::uint64_t>(-(amount + 1)) + 1 : static_cast<std::uint64_t>(amount);
    std::string text;
    if (short_form && v >= 1000) {
        const bool millions = v >= 1000000;
        const std::uint64_t tenths = v * 10 / (millions ? 1000000u : 1000u);  // rounded down: never shows more than it is
        text = std::to_string(tenths / 10);
        if (tenths < 1000 && tenths % 10 != 0) text += "." + std::to_string(tenths % 10);
        text += millions ? "M" : "K";
    } else {
        const std::string digits = std::to_string(v);
        for (std::size_t i = 0; i < digits.size(); ++i) {
            if (i > 0 && (digits.size() - i) % 3 == 0) text += ',';
            text += digits[i];
        }
    }
    return negative ? "-" + text : text;
}

bool OnSale(std::string_view from, std::string_view now_iso) {
    if (from.empty()) return true;
    std::int64_t f = 0, now = 0;
    if (!Seconds(from, &f) || !Seconds(now_iso, &now)) return false;
    return now >= f;
}

bool IsNew(std::string_view from, std::string_view now_iso) {
    std::int64_t f = 0, now = 0;
    if (from.empty() || !Seconds(from, &f) || !Seconds(now_iso, &now)) return false;
    return now >= f && now < f + std::int64_t{kNewDays} * 86400;
}

std::string DayMonth(std::string_view iso) {
    std::int64_t secs = 0;
    if (!Seconds(iso, &secs)) return {};
    const int day = (iso[8] - '0') * 10 + (iso[9] - '0');
    const int month = (iso[5] - '0') * 10 + (iso[6] - '0');
    return std::to_string(day) + " " + kMonths[month - 1];
}

std::uint32_t RarityColour(std::int64_t price) {
    if (price < 2000000) return 0x4B69FF;   // blue
    if (price < 5000000) return 0x8847FF;   // purple
    if (price < 7000000) return 0xC04FD8;   // pink
    if (price < 30000000) return 0xC8402C;  // red
    return 0xFFC74D;                         // gold: the summit and the gold guns
}

int DaysLeft(std::string_view ends_iso, std::string_view now_iso) {
    std::int64_t ends = 0, now = 0;
    if (!Seconds(ends_iso, &ends) || !Seconds(now_iso, &now)) return -1;
    if (ends <= now) return 0;
    return static_cast<int>((ends - now + 86399) / 86400);
}

std::string SeasonLine(const State& state, std::string_view now_iso) {
    if (!state.in_season) return "BETWEEN SEASONS";
    std::string name = state.season_name;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    std::string line = name + " SEASON";
    if (state.test) line += " (TEST)";
    const int days = DaysLeft(state.ends_at, now_iso);
    if (days == 1) line += " \xC2\xB7 1 DAY LEFT";
    else if (days > 1) line += " \xC2\xB7 " + std::to_string(days) + " DAYS LEFT";
    else if (days == 0) line += " \xC2\xB7 ENDS TODAY";
    return line;
}

bool PlayerIdText(std::string_view s) {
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

std::string LookWire(const Look& look, std::string_view player) {
    std::string out;
    auto add = [&](char key, std::string_view value, bool ok) {
        if (value.empty() || !ok) return;
        if (!out.empty()) out += ';';
        out += key;
        out += '=';
        out += value;
    };
    add('p', look.plate, ItemId(look.plate));
    add('t', look.title, ItemId(look.title));
    add('b', look.badge, ItemId(look.badge));
    add('c', look.colour, ItemId(look.colour));
    add('v', look.tier, ItemId(look.tier));
    const std::string count = look.count > 1 && !look.title.empty() ? std::to_string(std::min(look.count, 999)) : std::string();
    add('n', count, !count.empty());
    add('i', player, PlayerIdText(player));
    // The gun finishes last, as many as fit (an older reader refuses a wire over kLookWireMax).
    std::string finishes;
    for (const std::string& f : look.finishes) {
        if (!ItemId(f)) continue;
        const std::string next = finishes.empty() ? f : finishes + "," + f;
        if (out.size() + (out.empty() ? 0 : 1) + 2 + next.size() > kLookWireMax) break;
        finishes = next;
    }
    add('f', finishes, !finishes.empty());
    return out;
}

bool ParseLookWire(std::string_view text, Look* look, std::string* player) {
    if (text.size() > kLookWireMax) return false;
    Look l;
    std::string id;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find(';', start), text.size());
        const std::string_view part = text.substr(start, end - start);
        if (part.size() >= 2 && part[1] == '=') {
            const std::string_view value = part.substr(2);
            switch (part[0]) {
                case 'p': if (ItemId(value)) l.plate = value; break;
                case 't': if (ItemId(value)) l.title = value; break;
                case 'b': if (ItemId(value)) l.badge = value; break;
                case 'c': if (ItemId(value)) l.colour = value; break;
                case 'v': if (ItemId(value)) l.tier = value; break;
                case 'i': if (PlayerIdText(value)) id = value; break;
                case 'n': {
                    int n = 0;
                    bool ok = !value.empty() && value.size() <= 3;
                    for (const char ch : value) {
                        if (ch < '0' || ch > '9') ok = false;
                        else n = n * 10 + (ch - '0');
                    }
                    if (ok && n > 1) l.count = n;
                    break;
                }
                case 'f': {
                    std::size_t at = 0;
                    while (at <= value.size() && l.finishes.size() < 8) {
                        const std::size_t comma = std::min(value.find(',', at), value.size());
                        const std::string_view f = value.substr(at, comma - at);
                        if (ItemId(f)) l.finishes.emplace_back(f);
                        if (comma == value.size()) break;
                        at = comma + 1;
                    }
                    break;
                }
                default: break;
            }
        } else if (!part.empty()) {
            return false;
        }
        if (end == text.size()) break;
        start = end + 1;
    }
    if (look) *look = std::move(l);
    if (player) *player = std::move(id);
    return true;
}

Look Known(const Catalogue& catalogue, const Look& look) {
    Look out = look;
    auto keep = [&](std::string& id, Kind kind) {
        const Item* item = catalogue.Find(id);
        if (!item || item->kind != kind) id.clear();
    };
    keep(out.plate, Kind::Plate);
    keep(out.title, Kind::Title);
    keep(out.badge, Kind::Badge);
    keep(out.colour, Kind::Colour);
    if (out.title.empty()) out.count = 0;
    if (!out.tier.empty() && !catalogue.FindTier(out.tier)) out.tier.clear();
    // The finishes this catalogue knows, one a gun (the first).
    std::vector<std::string> finishes;
    std::set<std::string> guns;
    for (const std::string& f : look.finishes) {
        const Item* item = catalogue.Find(f);
        if (item == nullptr || item->kind != Kind::Finish || !guns.insert(item->gun).second) continue;
        finishes.push_back(f);
    }
    out.finishes = std::move(finishes);
    return out;
}

std::string FinishOn(const Catalogue& catalogue, const Look& look, std::string_view gun) {
    for (const std::string& f : look.finishes) {
        const Item* item = catalogue.Find(f);
        if (item != nullptr && item->kind == Kind::Finish && item->gun == gun) return f;
    }
    return {};
}

Look WearFinish(const Catalogue& catalogue, Look look, std::string_view gun, std::string_view item) {
    look.finishes.erase(std::remove_if(look.finishes.begin(), look.finishes.end(),
                                       [&](const std::string& f) {
                                           const Item* it = catalogue.Find(f);
                                           return it == nullptr || it->gun == gun;
                                       }),
                        look.finishes.end());
    if (!item.empty()) look.finishes.emplace_back(item);
    std::sort(look.finishes.begin(), look.finishes.end());
    return look;
}

std::optional<gunfinish::Paint> FinishPaint(const Catalogue& catalogue, std::string_view finish_item) {
    const Item* item = catalogue.Find(finish_item);
    const FinishDef* def = item != nullptr && item->kind == Kind::Finish ? catalogue.FindFinish(item->finish) : nullptr;
    if (def == nullptr) return std::nullopt;
    return def->paint;
}

std::vector<bool> QrModules(std::string_view text, int* size) {
    std::vector<bool> out;
    if (size) *size = 0;
    try {
        const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(std::string(text).c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int n = qr.getSize();
        out.reserve(static_cast<std::size_t>(n) * static_cast<std::size_t>(n));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) out.push_back(qr.getModule(x, y));
        if (size) *size = n;
    } catch (...) {
        out.clear();
    }
    return out;
}

}  // namespace rm::season
