#include "rm/crates.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

#include <nlohmann/json.hpp>

#include "rm/profile.h"
#include "rm/rng.h"

namespace rm::crates {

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

// Ids: lower case letters, digits and '-' (the lobby's wire and the season's items take them as they are).
bool IdText(std::string_view s, std::size_t most) {
    return !s.empty() && s.size() <= most &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

bool WireWord(std::string_view s) {
    return !s.empty() && s.size() <= 32 &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}

std::uint32_t ItemOf(const json& j) {
    if (j.is_number_integer()) return static_cast<std::uint32_t>(j.get<std::int64_t>());
    const std::string s = j.get<std::string>();
    return static_cast<std::uint32_t>(std::stoul(s, nullptr, 0));
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

int RarityAt(Rarity r) { return std::clamp(static_cast<int>(r), 0, kRarities - 1); }

template <class T>
const T* FindById(const std::vector<T>& all, std::string_view id) {
    for (const T& t : all)
        if (t.id == id) return &t;
    return nullptr;
}

}  // namespace

const char* WearName(int wear) { return wear <= 0 ? "mint" : wear == 1 ? "field" : "battered"; }
const char* WearLabel(int wear) { return wear <= 0 ? "MINT" : wear == 1 ? "FIELD" : "BATTERED"; }
float WearAmount(int wear) { return wear <= 0 ? 0.0f : wear == 1 ? 0.5f : 1.0f; }

const Gun* Catalogue::FindGun(std::string_view id) const { return FindById(guns, id); }
const Gun* Catalogue::GunOfItem(std::uint32_t game_item) const {
    for (const Gun& g : guns)
        if (g.item == game_item) return &g;
    return nullptr;
}
const Finish* Catalogue::FindFinish(std::string_view id) const { return FindById(finishes, id); }
const Look* Catalogue::FindLook(std::string_view id) const {
    for (const Look& l : looks)
        if (l.item.id == id) return &l;
    return nullptr;
}
const Crate* Catalogue::FindCrate(std::string_view id) const { return FindById(crates, id); }
const Pose* Catalogue::FindPose(std::string_view id) const { return FindById(poses, id); }

std::optional<Catalogue> LoadCatalogue(std::string_view json_text, std::string* error) {
    const auto fail = [&](const std::string& why) -> std::optional<Catalogue> {
        if (error) *error = "crates.json: " + why;
        return std::nullopt;
    };
    Catalogue c;
    try {
        const json j = json::parse(json_text);
        c.patterns = j.value("patterns", 1000);
        if (c.patterns < 1 || c.patterns > 9999) return fail("patterns must be 1 to 9999");
        c.scrap = j.value("scrap", 0.25);
        if (c.scrap < 0.0 || c.scrap > 1.0) return fail("scrap must be a share from 0 to 1");
        if (const auto o = j.find("odds"); o != j.end()) {
            int sum = 0;
            for (int r = 0; r < kRarities; ++r) {
                const std::string name(RarityName(static_cast<Rarity>(r)));
                c.odds[static_cast<std::size_t>(r)] = o->value(name, 0);
                if (c.odds[static_cast<std::size_t>(r)] < 0) return fail("odds can't be below 0");
                sum += c.odds[static_cast<std::size_t>(r)];
            }
            if (sum <= 0) return fail("odds need a weight");
        }
        if (const auto w = j.find("wear"); w != j.end()) {
            int sum = 0;
            for (int i = 0; i < kWears; ++i) {
                c.wear[static_cast<std::size_t>(i)] = w->value(WearName(i), 0);
                if (c.wear[static_cast<std::size_t>(i)] < 0) return fail("wear weights can't be below 0");
                sum += c.wear[static_cast<std::size_t>(i)];
            }
            if (sum <= 0) return fail("wear needs a weight");
        }
        for (const json& g : j.at("guns")) {
            Gun gun;
            gun.id = g.at("id").get<std::string>();
            if (!IdText(gun.id, 8) || c.FindGun(gun.id)) return fail("bad or repeated gun \"" + gun.id + "\"");
            gun.name = g.at("name").get<std::string>();
            gun.item = ItemOf(g.at("item"));
            gun.model = g.at("model").get<std::string>();
            if (gunfinish::GameArchiveName(gun.model).empty()) return fail("gun " + gun.id + " has a model that is not wpNN");
            c.guns.push_back(std::move(gun));
        }
        for (const json& f : j.at("finishes")) {
            Finish def;
            def.id = f.at("id").get<std::string>();
            // At most 10, as the season's (its drops' keys grow: rm::gunmodel::BesideFolder hashes a long id).
            if (!IdText(def.id, 10) || def.id.find('-') != std::string::npos || c.FindFinish(def.id))
                return fail("bad or repeated finish \"" + def.id + "\"");
            def.name = f.at("name").get<std::string>();
            const auto pattern = gunfinish::PatternOf(f.at("pattern").get<std::string>());
            if (!pattern) return fail("finish " + def.id + " has an unknown pattern");
            def.paint.pattern = *pattern;
            def.paint.scale = f.value("scale", 5.0f);
            def.paint.shine = f.value("shine", 1.0f);
            def.paint.seed = gunfinish::Seed(def.id);
            for (const json& stop : f.at("ramp")) {
                std::uint32_t rgb = 0;
                if (!stop.is_array() || stop.size() != 2 || !stop[0].is_number() || !HexColour(stop[1], &rgb))
                    return fail("finish " + def.id + " has a bad ramp stop");
                const float at = stop[0].get<float>();
                if (at < 0.0f || at > 1.0f || (!def.paint.ramp.empty() && at < def.paint.ramp.back().at))
                    return fail("finish " + def.id + "'s ramp must go up from 0 to 1");
                def.paint.ramp.push_back({at, rgb});
            }
            if (def.paint.ramp.empty()) return fail("finish " + def.id + " has no ramp");
            if (!HexColour(f.at("menu"), &def.menu)) return fail("finish " + def.id + " has a bad menu colour");
            const auto rarity = ParseRarity(f.at("rarity").get<std::string>());
            if (!rarity || RarityAt(*rarity) != static_cast<int>(*rarity)) return fail("finish " + def.id + " has an unknown rarity");
            def.rarity = *rarity;
            if (const auto gs = f.find("guns"); gs != f.end())
                for (const json& g : *gs) {
                    def.guns.push_back(g.get<std::string>());
                    if (!c.FindGun(def.guns.back())) return fail("finish " + def.id + " names a gun that isn't listed");
                }
            if (f.value("illustrated", false)) {
                def.paint.design = gunfinish::DesignOf(def.id);
                if (!def.paint.design || def.guns.size() != 1 || def.guns.front() != def.paint.design->gun)
                    return fail("wrong gun or unknown print for " + def.id);
                def.review = f.value("review", std::vector<int>{});
                for (int n : def.review)
                    if (n < 1 || n > (def.paint.Fixed() ? 1 : c.patterns) || std::count(def.review.begin(), def.review.end(), n) != 1)
                        return fail("bad review pattern for " + def.id);
            }
            c.finishes.push_back(std::move(def));
        }
        for (const json& it : j.at("looks")) {
            Look look;
            season::Item& item = look.item;
            item.id = it.at("id").get<std::string>();
            if (!IdText(item.id, 32) || !IsLookId(item.id) || c.FindLook(item.id)) return fail("bad or repeated look \"" + item.id + "\"");
            const auto kind = season::KindOf(it.at("kind").get<std::string>());
            if (!kind || (*kind != season::Kind::Plate && *kind != season::Kind::Title && *kind != season::Kind::Badge && *kind != season::Kind::Colour))
                return fail("look " + item.id + " must be a plate, title, badge or colour");
            item.kind = *kind;
            item.season = 0;
            item.hidden = true;
            item.name = it.at("name").get<std::string>();
            item.about = it.value("about", std::string());
            const auto rarity = ParseRarity(it.at("rarity").get<std::string>());
            if (!rarity || static_cast<int>(*rarity) >= kRarities) return fail("look " + item.id + " has an unknown rarity");
            look.rarity = *rarity;
            switch (item.kind) {
                case season::Kind::Plate:
                    item.style = it.value("style", std::string("gradient"));
                    if (item.style != "gradient" && item.style != "stripes") return fail("plate " + item.id + " has an unknown style");
                    for (const json& col : it.at("colors")) {
                        std::uint32_t v = 0;
                        if (!HexColour(col, &v)) return fail("plate " + item.id + " has a colour that is not #rrggbb");
                        item.colors.push_back(v);
                    }
                    if (item.colors.size() < 2) return fail("plate " + item.id + " needs two colours or more");
                    if (it.contains("line") && !HexColour(it["line"], &item.line)) return fail("plate " + item.id + " has a bad line");
                    break;
                case season::Kind::Title:
                    item.text = it.at("text").get<std::string>();
                    if (item.text.empty() || item.text.size() > 24) return fail("title " + item.id + " needs 1 to 24 characters");
                    break;
                case season::Kind::Badge:
                    item.icon = it.at("icon").get<std::string>();
                    if (!HexColour(it.at("tint"), &item.tint)) return fail("badge " + item.id + " has a bad tint");
                    break;
                default:
                    if (!HexColour(it.at("color"), &item.color) || !HexColour(it.at("glow"), &item.glow))
                        return fail("colour " + item.id + " needs color and glow as #rrggbb");
                    break;
            }
            c.looks.push_back(std::move(look));
        }
        for (const json& cr : j.at("crates")) {
            Crate crate;
            crate.id = cr.at("id").get<std::string>();
            if (!IdText(crate.id, 16) || c.FindCrate(crate.id)) return fail("bad or repeated crate \"" + crate.id + "\"");
            crate.name = cr.at("name").get<std::string>();
            crate.about = cr.value("about", std::string());
            crate.price = cr.at("price").get<std::int64_t>();
            if (crate.price <= 0) return fail("crate " + crate.id + " has no price");
            crate.season = cr.value("season", 0);
            crate.from = cr.value("from", std::string());
            if (!crate.from.empty() && season::DayMonth(crate.from).empty()) return fail("crate " + crate.id + " has a bad from date");
            const json none = json::array();
            for (const json& g : cr.value("guns", none)) {
                crate.guns.push_back(g.get<std::string>());
                if (!c.FindGun(crate.guns.back())) return fail("crate " + crate.id + " names a gun that isn't listed");
            }
            for (const json& f : cr.value("finishes", none)) {
                crate.finishes.push_back(f.get<std::string>());
                if (!c.FindFinish(crate.finishes.back())) return fail("crate " + crate.id + " names a finish that isn't listed");
            }
            if (!crate.finishes.empty() && crate.guns.empty()) return fail("crate " + crate.id + " has finishes but no gun");
            for (const json& l : cr.value("looks", none)) {
                crate.looks.push_back(l.get<std::string>());
                if (!c.FindLook(crate.looks.back())) return fail("crate " + crate.id + " names a look that isn't listed");
            }
            // Its taunts (the Taunts workshop, t-sell "crate"): listed after the poses, so they are checked below.
            for (const json& t : cr.value("taunts", none)) crate.taunts.push_back(t.get<std::string>());
            if (crate.finishes.empty() && crate.looks.empty() && crate.taunts.empty()) return fail("crate " + crate.id + " holds nothing");
            c.crates.push_back(std::move(crate));
        }
        if (const auto ps = j.find("poses"); ps != j.end())
            for (const json& p : *ps) {
                Pose pose;
                pose.id = p.at("id").get<std::string>();
                if (!IdText(pose.id, 24) || c.FindPose(pose.id)) return fail("bad or repeated pose \"" + pose.id + "\"");
                pose.name = p.at("name").get<std::string>();
                pose.about = p.value("about", std::string());
                pose.price = p.value("price", std::int64_t{0});  // none: the crate's alone
                if (pose.price < 0) return fail("pose " + pose.id + " has a price below 0");
                pose.from = p.value("from", std::string());
                pose.icon = p.value("icon", std::string("person"));
                pose.archive = p.at("archive").get<std::string>();
                pose.list = p.at("list").get<std::string>();
                pose.index = p.at("index").get<int>();
                pose.speed = p.value("speed", 1.0f);
                pose.seconds = p.value("seconds", 2.3f);
                pose.start = p.value("start", 0.0f);
                pose.sound = p.value("sound", std::string());
                pose.sound_at = p.value("sound_at", 0.0f);
                if (const auto r = p.find("rarity"); r != p.end()) {
                    const auto rarity = ParseRarity(r->get<std::string>());
                    if (!rarity || static_cast<int>(*rarity) >= kRarities) return fail("pose " + pose.id + " has an unknown rarity");
                    pose.rarity = *rarity;
                }
                if (pose.archive.empty() || pose.list.empty() || pose.index < 0 || pose.index > 255 || pose.speed <= 0.0f ||
                    pose.seconds <= 0.0f || pose.seconds > 10.0f || pose.start < 0.0f || pose.start > 30.0f)
                    return fail("pose " + pose.id + " needs its archive, list, a motion 0 to 255, a speed, 0 to 10 seconds and a start 0 to 30");
                if (!pose.sound.empty() && (!WireWord(pose.sound) || pose.sound_at < 0.0f || pose.sound_at > 10.0f))
                    return fail("pose " + pose.id + " has a bad sound (a file name of letters, digits, '-' and '_'; 0 to 10 seconds in)");
                c.poses.push_back(std::move(pose));
            }
        for (Crate& crate : c.crates)
            for (const std::string& t : crate.taunts) {
                const Pose* pose = c.FindPose(t);
                if (pose == nullptr) return fail("crate " + crate.id + " names a taunt that isn't listed");
                if (std::count(crate.taunts.begin(), crate.taunts.end(), t) > 1) return fail("crate " + crate.id + " names " + t + " twice");
            }
        // A taunt with no price comes from a crate, or it could never be had.
        for (const Pose& pose : c.poses) {
            if (pose.Sold()) continue;
            if (std::none_of(c.crates.begin(), c.crates.end(), [&](const Crate& cr) {
                    return std::find(cr.taunts.begin(), cr.taunts.end(), pose.id) != cr.taunts.end();
                }))
                return fail("pose " + pose.id + " has no price and no crate gives it");
        }
    } catch (const std::exception& e) {
        return fail(e.what());
    }
    if (c.crates.empty()) return fail("no crate");
    return c;
}

bool IsLookId(std::string_view id) { return id.rfind(kLookPrefix, 0) == 0; }

void AddTo(season::Catalogue& season, const Catalogue& cat) {
    for (const Look& l : cat.looks)
        if (season.Find(l.item.id) == nullptr) season.items.push_back(l.item);
}

std::vector<Entry> Contents(const Catalogue& cat, const Crate& crate) {
    std::vector<Entry> out;
    for (const std::string& fid : crate.finishes) {
        const Finish* f = cat.FindFinish(fid);
        if (f == nullptr) continue;
        for (const std::string& gid : crate.guns) {
            if (!f->guns.empty() && std::find(f->guns.begin(), f->guns.end(), gid) == f->guns.end()) continue;
            Entry c;
            c.finish = fid;
            c.gun = gid;
            c.rarity = f->rarity;
            out.push_back(std::move(c));
        }
    }
    for (const std::string& lid : crate.looks) {
        const Look* l = cat.FindLook(lid);
        if (l == nullptr) continue;
        Entry c;
        c.look = true;
        c.item = lid;
        c.rarity = l->rarity;
        out.push_back(std::move(c));
    }
    for (const std::string& tid : crate.taunts) {
        const Pose* t = cat.FindPose(tid);
        if (t == nullptr) continue;
        Entry c;
        c.taunt = true;
        c.item = tid;
        c.rarity = t->rarity;
        out.push_back(std::move(c));
    }
    return out;
}

std::array<double, kRarities> Chances(const Catalogue& cat, const Crate& crate) {
    std::array<bool, kRarities> has{};
    for (const Entry& c : Contents(cat, crate)) has[static_cast<std::size_t>(RarityAt(c.rarity))] = true;
    double sum = 0.0;
    for (int r = 0; r < kRarities; ++r)
        if (has[static_cast<std::size_t>(r)]) sum += cat.odds[static_cast<std::size_t>(r)];
    std::array<double, kRarities> out{};
    for (int r = 0; r < kRarities; ++r)
        out[static_cast<std::size_t>(r)] = has[static_cast<std::size_t>(r)] && sum > 0.0 ? 100.0 * cat.odds[static_cast<std::size_t>(r)] / sum : 0.0;
    return out;
}

namespace {
// A look or a taunt the player owns already (a finish is never owned: each drop is its own).
bool Owned(const Entry& c, const StringSet& owned_looks, const StringSet& owned_taunts) {
    return c.look ? owned_looks.count(c.item) > 0 : c.taunt ? owned_taunts.count(c.item) > 0 : false;
}
bool IsFinish(const Entry& c) { return !c.look && !c.taunt; }
}  // namespace

int NewLeft(const Catalogue& cat, const Crate& crate, const StringSet& owned_looks, const StringSet& owned_taunts) {
    if (!crate.finishes.empty()) return -1;
    int left = 0;
    for (const Entry& c : Contents(cat, crate)) left += Owned(c, owned_looks, owned_taunts) ? 0 : 1;
    return left;
}

Draw DrawOne(const Catalogue& cat, const Crate& crate, const StringSet& owned_looks, Rng& rng, const StringSet& owned_taunts) {
    const std::vector<Entry> all = Contents(cat, crate);
    Draw out;
    if (all.empty()) return out;
    std::array<double, kRarities> weights{};
    {
        const std::array<double, kRarities> chances = Chances(cat, crate);
        for (int r = 0; r < kRarities; ++r) weights[static_cast<std::size_t>(r)] = chances[static_cast<std::size_t>(r)];
    }
    // A crate of new things alone (no finish to fall back on): the rarities with nothing left are not drawn.
    if (crate.finishes.empty()) {
        std::array<bool, kRarities> left{};
        for (const Entry& c : all)
            if (!Owned(c, owned_looks, owned_taunts)) left[static_cast<std::size_t>(RarityAt(c.rarity))] = true;
        double sum = 0.0;
        for (int r = 0; r < kRarities; ++r) {
            if (!left[static_cast<std::size_t>(r)]) weights[static_cast<std::size_t>(r)] = 0.0;
            sum += weights[static_cast<std::size_t>(r)];
        }
        if (sum <= 0.0) return out;  // nothing left: Open refuses before drawing
    }
    std::size_t rarity = rng.WeightedIndex(weights);
    if (rarity >= weights.size()) rarity = 0;
    // That rarity's things: its finishes, and its name looks and taunts not owned yet; every one owned, its finishes alone.
    std::vector<const Entry*> pool, finishes;
    for (const Entry& c : all) {
        if (RarityAt(c.rarity) != static_cast<int>(rarity)) continue;
        if (IsFinish(c)) finishes.push_back(&c);
        if (!Owned(c, owned_looks, owned_taunts)) pool.push_back(&c);
    }
    if (pool.empty()) pool = finishes;
    if (pool.empty()) {
        // Only owned looks at this rarity and no finish: any finish at all (a crate of looks alone gives a look again).
        for (const Entry& c : all)
            if (IsFinish(c)) pool.push_back(&c);
        if (pool.empty())
            for (const Entry& c : all) pool.push_back(&c);
    }
    out.what = *pool[rng.Index(pool.size())];
    if (IsFinish(out.what)) {
        const Finish* f = cat.FindFinish(out.what.finish);
        out.pattern = f && f->paint.Fixed() ? 1 : static_cast<int>(rng.UniformInt(1, cat.patterns));
        const std::array<double, kWears> wear{static_cast<double>(cat.wear[0]), static_cast<double>(cat.wear[1]), static_cast<double>(cat.wear[2])};
        const std::size_t w = rng.WeightedIndex(wear);
        out.wear = w < wear.size() ? static_cast<int>(w) : 0;
    }
    return out;
}

std::uint32_t DropSeed(std::string_view finish, int pattern) {
    // The finish's own seed (a season finish's), mixed with its pattern number (splitmix's finaliser).
    std::uint64_t x = (static_cast<std::uint64_t>(gunfinish::Seed(finish)) << 32) ^ static_cast<std::uint64_t>(static_cast<std::uint32_t>(pattern));
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return static_cast<std::uint32_t>(x ^ (x >> 32));
}

gunfinish::Paint DropPaint(const Finish& finish, int pattern, int wear) {
    gunfinish::Paint p = finish.paint;
    if (p.design) {
        p.ink = finish.layers[static_cast<std::size_t>(std::clamp(wear, 0, kWears - 1))];
        if (p.Fixed()) pattern = 1;
        else if (pattern == 0) pattern = finish.review.empty() ? 1 : finish.review.front();  // reel
    }
    p.seed = DropSeed(finish.id, pattern);
    p.wear = WearAmount(wear);
    return p;
}

std::string DropFinishKey(std::string_view finish, int pattern, int wear) {
    return std::string(finish) + "-" + std::to_string(pattern) + "-" + std::to_string(std::clamp(wear, 0, kWears - 1));
}

std::string DropName(const Catalogue& cat, const CrateDrop& drop) {
    const Finish* f = cat.FindFinish(drop.finish);
    const Gun* g = cat.FindGun(drop.gun);
    return Upper((f != nullptr ? f->name : drop.finish) + " " + (g != nullptr ? g->name : drop.gun));
}

std::string PatternText(int pattern) {
    char text[16];
    std::snprintf(text, sizeof text, "#%04d", std::max(0, pattern));
    return text;
}

// ---- the partner's wire ------------------------------------------------------------------------------------------------------

std::string WornWire(const Worn& worn) {
    std::string pose = !worn.pose.empty() && WireWord(worn.pose) ? "o=" + worn.pose : std::string();
    // The set (the Taunts workshop): "t=" and its four slots, an empty one as nothing between its commas; none at all when
    // every slot is empty or OWN TAUNT alone is on top (what an older partner's PC plays anyway).
    std::string taunts;
    bool any = false;
    for (int i = 0; i < kTauntSlots; ++i) {
        const std::string& t = worn.taunts[static_cast<std::size_t>(i)];
        const bool ok = !t.empty() && WireWord(t);
        taunts += (i == 0 ? "" : ",") + (ok ? t : std::string());
        any = any || (ok && !(i == 0 && t == kOwnTaunt));
    }
    taunts = any ? "t=" + taunts : std::string();
    const std::size_t tail = (pose.empty() ? 0 : 1 + pose.size()) + (taunts.empty() ? 0 : 1 + taunts.size());
    std::string out;
    std::string drops;
    std::set<std::string> guns;
    for (const Worn::Drop& d : worn.drops) {
        if (!WireWord(d.gun) || !WireWord(d.finish) || d.pattern < 1 || d.pattern > 999999 || d.wear < 0 || d.wear >= kWears) continue;
        if (!guns.insert(d.gun).second) continue;
        const std::string one = d.gun + "." + d.finish + "." + std::to_string(d.pattern) + "." + std::to_string(d.wear);
        const std::string next = drops.empty() ? one : drops + "," + one;
        if (2 + next.size() + tail > kWireMax) break;
        drops = next;
    }
    if (!drops.empty()) out = "d=" + drops;
    if (!pose.empty()) out += (out.empty() ? "" : ";") + pose;
    if (!taunts.empty()) out += (out.empty() ? "" : ";") + taunts;
    return out;
}

bool ParseWornWire(std::string_view text, Worn* worn) {
    if (text.size() > kWireMax) return false;
    Worn w;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find(';', start), text.size());
        const std::string_view part = text.substr(start, end - start);
        if (part.size() >= 2 && part[1] == '=') {
            const std::string_view value = part.substr(2);
            if (part[0] == 'o' && WireWord(value)) w.pose = value;
            if (part[0] == 't') {
                std::size_t at = 0;
                for (int i = 0; i < kTauntSlots; ++i) {
                    const std::size_t comma = std::min(value.find(',', at), value.size());
                    const std::string_view one = value.substr(std::min(at, value.size()), comma - std::min(at, value.size()));
                    if (WireWord(one)) w.taunts[static_cast<std::size_t>(i)] = one;
                    if (comma >= value.size()) break;
                    at = comma + 1;
                }
            }
            if (part[0] == 'd') {
                std::size_t at = 0;
                while (at < value.size() && w.drops.size() < 16) {
                    const std::size_t comma = std::min(value.find(',', at), value.size());
                    const std::string_view one = value.substr(at, comma - at);
                    // gun.finish.pattern.wear
                    std::vector<std::string_view> bits;
                    std::size_t b = 0;
                    while (b <= one.size()) {
                        const std::size_t dot = std::min(one.find('.', b), one.size());
                        bits.push_back(one.substr(b, dot - b));
                        if (dot == one.size()) break;
                        b = dot + 1;
                    }
                    const auto number = [](std::string_view s, int* out) {
                        if (s.empty() || s.size() > 6) return false;
                        int n = 0;
                        for (const char ch : s) {
                            if (ch < '0' || ch > '9') return false;
                            n = n * 10 + (ch - '0');
                        }
                        *out = n;
                        return true;
                    };
                    Worn::Drop d;
                    if (bits.size() == 4 && WireWord(bits[0]) && WireWord(bits[1]) && number(bits[2], &d.pattern) && number(bits[3], &d.wear) &&
                        d.pattern >= 1 && d.wear < kWears) {
                        d.gun = bits[0];
                        d.finish = bits[1];
                        if (std::none_of(w.drops.begin(), w.drops.end(), [&](const Worn::Drop& x) { return x.gun == d.gun; })) w.drops.push_back(d);
                    }
                    if (comma == value.size()) break;
                    at = comma + 1;
                }
            }
        } else if (!part.empty() && part.find('=') == std::string_view::npos) {
            return false;  // a later version's field (any key=value) is skipped; a part without a key is no wire of ours
        }
        start = end + 1;
    }
    if (worn) *worn = std::move(w);
    return true;
}

// Enforce the print registration on both sides. A saved roll can predate today's catalogue.
static bool KnownDrop(const Catalogue& cat, const Worn::Drop& d) {
    const Finish* f = cat.FindFinish(d.finish);
    if (!cat.FindGun(d.gun) || !f) return false;
    return !f->paint.design || (d.gun == f->paint.design->gun && d.pattern >= 1 && d.pattern <= (f->paint.Fixed() ? 1 : cat.patterns) &&
                                d.wear >= 0 && d.wear < kWears);
}

Worn WornOf(const Catalogue& cat, const Profile& profile) {
    Worn out;
    for (const auto& [gun, serial] : profile.crates.worn) {
        const CrateDrop* d = FindDrop(profile, serial);
        if (d == nullptr || d->gun != gun) continue;
        Worn::Drop drop{d->gun, d->finish, d->pattern, d->wear};
        if (KnownDrop(cat, drop)) out.drops.push_back(std::move(drop));
    }
    out.pose = PoseWorn(cat, profile, false);
    out.taunts = WornTaunts(cat, profile, false);
    return out;
}

Worn Known(const Catalogue& cat, const Worn& worn) {
    Worn out;
    for (const Worn::Drop& d : worn.drops)
        if (KnownDrop(cat, d)) out.drops.push_back(d);
    if (cat.FindPose(worn.pose) != nullptr) out.pose = worn.pose;
    for (std::size_t i = 0; i < out.taunts.size(); ++i) {
        const std::string& t = worn.taunts[i];
        if (t == kOwnTaunt || cat.FindPose(t) != nullptr) out.taunts[i] = t;
    }
    return out;
}

// ---- the profile's side --------------------------------------------------------------------------------------------------------

const CrateDrop* FindDrop(const Profile& profile, std::int64_t serial) {
    for (const CrateDrop& d : profile.crates.drops)
        if (d.serial == serial) return &d;
    return nullptr;
}

const CrateDrop* WornOn(const Profile& profile, std::string_view gun) {
    const auto it = profile.crates.worn.find(gun);
    if (it == profile.crates.worn.end()) return nullptr;
    const CrateDrop* d = FindDrop(profile, it->second);
    return d != nullptr && d->gun == gun ? d : nullptr;
}

Result<Opened> Open(const Catalogue& cat, Profile& profile, std::string_view crate_id, int count, std::uint64_t seed, std::string_view today,
                    std::string_view now_iso, bool for_show) {
    const Crate* crate = cat.FindCrate(crate_id);
    if (crate == nullptr) return Status::Error(ErrorCode::UnknownId, "no crate '" + std::string(crate_id) + "'");
    if (count < 1 || count > 5) return Status::Error(ErrorCode::InvalidArgument, "a crate opens 1 to 5 at once");
    if (!crate->from.empty() && !season::OnSale(crate->from, now_iso))
        return Status::Error(ErrorCode::Locked, crate->name + " is on sale from " + season::DayMonth(crate->from));
    CratesRecord& rec = profile.crates;
    // A crate of new things alone opens only for what is left (OPEN 5 with three left: not opened, it says so).
    if (const int left = NewLeft(cat, *crate, rec.looks, rec.poses); left >= 0 && left < count) {
        return Status::Error(ErrorCode::NotEligible, left == 0 ? "you own everything in the " + crate->name
                                                               : "only " + std::to_string(left) + " left to find in the " + crate->name);
    }
    Opened out;
    out.free_used = for_show ? 0 : std::min(rec.free, count);
    out.spent = for_show ? 0 : crate->price * (count - out.free_used);
    if (out.spent > profile.credits.balance())
        return Status::Error(ErrorCode::InsufficientFunds, crate->name + " x" + std::to_string(count) + " costs " + std::to_string(out.spent) +
                                                               ", balance " + std::to_string(profile.credits.balance()));
    Rng rng = Rng::Derive(seed, "crate");
    StringSet looks = rec.looks, taunts = rec.poses;
    for (int i = 0; i < count; ++i) {
        Draw d = DrawOne(cat, *crate, looks, rng, taunts);
        if (d.what.look) looks.insert(d.what.item);
        if (d.what.taunt) taunts.insert(d.what.item);
        out.draws.push_back(std::move(d));
    }
    if (for_show) {
        out.drops.assign(out.draws.size(), 0);
        return out;
    }
    if (out.spent > 0) {
        const std::string tx = "crate:" + std::to_string(rec.opened + 1);
        if (profile.credits.Debit(tx, out.spent) != TxResult::Applied)
            return Status::Error(ErrorCode::InsufficientFunds, "the Credits could not be taken (" + tx + ")");
    }
    rec.free -= out.free_used;
    rec.opened += count;
    for (const Draw& d : out.draws) {
        if (d.what.look) {
            out.drops.push_back(0);
            if (rec.looks.insert(d.what.item).second) rec.unseen.insert(d.what.item);
            continue;
        }
        if (d.what.taunt) {
            // Yours, NEW in the WARDROBE's TAUNTS, and in the set's first empty slot when there is one.
            out.drops.push_back(0);
            if (rec.poses.insert(d.what.item).second) {
                rec.unseen.insert(d.what.item);
                if (std::find(rec.taunts.begin(), rec.taunts.end(), d.what.item) == rec.taunts.end())
                    for (std::string& slot : rec.taunts)
                        if (slot.empty()) {
                            slot = d.what.item;
                            break;
                        }
            }
            continue;
        }
        if (d.what.item.empty() && d.what.finish.empty()) {  // nothing drawn (a crate of new things, all owned)
            out.drops.push_back(0);
            continue;
        }
        CrateDrop drop;
        drop.serial = rec.next_serial++;
        drop.crate = crate->id;
        drop.gun = d.what.gun;
        drop.finish = d.what.finish;
        drop.pattern = d.pattern;
        drop.wear = d.wear;
        drop.at = std::string(today);
        out.drops.push_back(drop.serial);
        rec.unseen.insert(DropKey(drop.serial));
        rec.drops.push_back(std::move(drop));
    }
    return out;
}

std::int64_t ScrapValue(const Catalogue& cat, const CrateDrop& drop) {
    const Crate* crate = cat.FindCrate(drop.crate);
    return crate == nullptr ? 0 : static_cast<std::int64_t>(std::llround(static_cast<double>(crate->price) * cat.scrap));
}

Result<std::int64_t> Scrap(const Catalogue& cat, Profile& profile, std::int64_t serial) {
    CratesRecord& rec = profile.crates;
    const auto it = std::find_if(rec.drops.begin(), rec.drops.end(), [&](const CrateDrop& d) { return d.serial == serial; });
    if (it == rec.drops.end()) return Status::Error(ErrorCode::UnknownId, "no drop " + std::to_string(serial));
    if (const auto w = rec.worn.find(it->gun); w != rec.worn.end() && w->second == serial)
        return Status::Error(ErrorCode::NotEligible, "take it off before scrapping it");
    const std::int64_t value = ScrapValue(cat, *it);
    if (value > 0) {
        const std::string tx = "scrap:" + std::to_string(serial);
        const TxResult r = profile.credits.Credit(tx, value);
        if (r != TxResult::Applied && r != TxResult::AlreadyApplied) return Status::Error(ErrorCode::InvalidAmount, "the scrap's Credits were refused");
    }
    rec.unseen.erase(DropKey(serial));
    rec.drops.erase(it);
    return value;
}

Result<bool> WearDrop(const Catalogue& cat, Profile& profile, std::int64_t serial) {
    (void)cat;
    CratesRecord& rec = profile.crates;
    const CrateDrop* d = FindDrop(profile, serial);
    if (d == nullptr) return Status::Error(ErrorCode::UnknownId, "no drop " + std::to_string(serial));
    const std::string gun = d->gun;
    if (const auto w = rec.worn.find(gun); w != rec.worn.end() && w->second == serial) {
        rec.worn.erase(w);
        return false;
    }
    rec.worn[gun] = serial;
    return true;
}

bool TakeOffGun(Profile& profile, std::string_view gun) {
    const auto it = profile.crates.worn.find(gun);
    if (it == profile.crates.worn.end()) return false;
    profile.crates.worn.erase(it);
    return true;
}

std::string& LookSlot(Profile& profile, season::Kind slot) {
    CratesRecord& r = profile.crates;
    switch (slot) {
        case season::Kind::Plate: return r.plate;
        case season::Kind::Badge: return r.badge;
        case season::Kind::Colour: return r.colour;
        default: return r.title;
    }
}

std::optional<season::Kind> WearLook(const Catalogue& cat, Profile& profile, std::string_view item, bool everything) {
    const Look* look = cat.FindLook(item);
    if (look == nullptr || !(everything || profile.crates.looks.count(item) > 0)) return std::nullopt;
    std::string& worn = LookSlot(profile, look->item.kind);
    if (worn == item) worn.clear();
    else worn = std::string(item);
    return look->item.kind;
}

season::Look WornLooks(const Catalogue& cat, const Profile& profile, bool everything) {
    season::Look out;
    const CratesRecord& r = profile.crates;
    const auto keep = [&](const std::string& id, season::Kind slot) {
        const Look* look = cat.FindLook(id);
        return look != nullptr && look->item.kind == slot && (everything || r.looks.count(id) > 0) ? id : std::string();
    };
    out.plate = keep(r.plate, season::Kind::Plate);
    out.title = keep(r.title, season::Kind::Title);
    out.badge = keep(r.badge, season::Kind::Badge);
    out.colour = keep(r.colour, season::Kind::Colour);
    return out;
}

namespace {
// A pose's list as a path part and a file name: its archive's name and its list's, lower case, '_' between ("uem80_em80_pr").
std::string PoseLeaf(const Pose& pose) {
    const std::size_t cut = pose.list.find_last_of("\\/");
    std::string leaf = pose.archive + "_" + (cut == std::string::npos ? pose.list : pose.list.substr(cut + 1));
    for (char& ch : leaf) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))) ch = '_';
    }
    return leaf;
}
constexpr std::uint32_t kTypeMotionList = 0x76820D81;  // rMotionList (.lmt)
}  // namespace

std::string PoseListPath(const Pose& pose) { return "pawn\\pl\\rm\\pose\\" + PoseLeaf(pose); }
std::string PoseArchiveName(const Pose& pose) { return "rmPose_" + PoseLeaf(pose); }

std::optional<fx::Bytes> BuildPoseArchive(const fx::Bytes& source, const Pose& pose) {
    std::optional<fx::Bytes> list = fx::ReadArchiveEntry(source, pose.list, kTypeMotionList);
    if (!list || list->empty()) return std::nullopt;
    fx::Bytes out = fx::WriteArchive({fx::ArcEntry{PoseListPath(pose), kTypeMotionList, std::move(*list)}});
    if (out.empty()) return std::nullopt;
    return out;
}

namespace {
// Into the set's first empty slot (one already in the set stays where it is). True when it went in.
bool IntoSet(CratesRecord& rec, const std::string& id) {
    if (std::find(rec.taunts.begin(), rec.taunts.end(), id) != rec.taunts.end()) return false;
    for (std::string& slot : rec.taunts)
        if (slot.empty()) {
            slot = id;
            return true;
        }
    return false;
}
}  // namespace

Result<std::int64_t> BuyPose(const Catalogue& cat, Profile& profile, std::string_view id) {
    const Pose* pose = cat.FindPose(id);
    if (pose == nullptr) return Status::Error(ErrorCode::UnknownId, "no pose '" + std::string(id) + "'");
    if (profile.crates.poses.count(id) > 0) return Status::Error(ErrorCode::AlreadyUnlocked, pose->name + " is yours already");
    if (!pose->Sold()) return Status::Error(ErrorCode::NotEligible, pose->name + " comes only from a crate");
    const std::string tx = "unlock:pose:" + pose->id;
    const TxResult r = profile.credits.Debit(tx, pose->price);
    if (r == TxResult::AlreadyApplied) {
        profile.crates.poses.insert(pose->id);  // the ledger says it was bought: the pose again
        return std::int64_t{0};
    }
    if (r != TxResult::Applied)
        return Status::Error(ErrorCode::InsufficientFunds, pose->name + " costs " + std::to_string(pose->price) + ", balance " +
                                                               std::to_string(profile.credits.balance()));
    profile.crates.poses.insert(pose->id);
    profile.crates.unseen.insert(pose->id);  // NEW in the WARDROBE's TAUNTS until the cursor rests on it
    IntoSet(profile.crates, pose->id);
    return pose->price;
}

const char* SlotName(int slot) {
    switch (slot) {
        case 0: return "UP";
        case 1: return "RIGHT";
        case 2: return "DOWN";
        case 3: return "LEFT";
        default: return "";
    }
}

bool TauntOwned(const Catalogue& cat, const Profile& profile, std::string_view id, bool everything) {
    if (id == kOwnTaunt) return true;
    return cat.FindPose(id) != nullptr && (everything || profile.crates.poses.count(id) > 0);
}

TauntSet WornTaunts(const Catalogue& cat, const Profile& profile, bool everything) {
    TauntSet out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const std::string& t = profile.crates.taunts[i];
        if (!t.empty() && TauntOwned(cat, profile, t, everything)) out[i] = t;
    }
    return out;
}

Status SetTauntSlot(const Catalogue& cat, Profile& profile, int slot, std::string_view id, bool everything) {
    if (slot < 0 || slot >= kTauntSlots) return Status::Error(ErrorCode::InvalidArgument, "a set has four slots");
    if (id != kOwnTaunt && cat.FindPose(id) == nullptr) return Status::Error(ErrorCode::UnknownId, "no taunt '" + std::string(id) + "'");
    if (!TauntOwned(cat, profile, id, everything)) return Status::Error(ErrorCode::Locked, std::string(id) + " is not yours");
    for (std::string& s : profile.crates.taunts)
        if (s == id) s.clear();
    profile.crates.taunts[static_cast<std::size_t>(slot)] = std::string(id);
    return Status::Success();
}

bool ClearTauntSlot(Profile& profile, int slot) {
    if (slot < 0 || slot >= kTauntSlots) return false;
    std::string& s = profile.crates.taunts[static_cast<std::size_t>(slot)];
    if (s.empty()) return false;
    s.clear();
    return true;
}

int TapSlot(const TauntSet& set) {
    for (int i = 0; i < kTauntSlots; ++i)
        if (!set[static_cast<std::size_t>(i)].empty()) return i;
    return -1;
}

int TauntsIn(const TauntSet& set) {
    return static_cast<int>(std::count_if(set.begin(), set.end(), [](const std::string& s) { return !s.empty(); }));
}

Status SetClearPose(const Catalogue& cat, Profile& profile, std::string_view id, bool everything) {
    if (id.empty() || id == kRandomPose || id == kOwnTaunt) {
        profile.crates.pose = id == kRandomPose ? std::string(kRandomPose) : std::string();
        return Status::Success();
    }
    if (cat.FindPose(id) == nullptr) return Status::Error(ErrorCode::UnknownId, "no taunt '" + std::string(id) + "'");
    if (!TauntOwned(cat, profile, id, everything)) return Status::Error(ErrorCode::Locked, std::string(id) + " is not yours");
    profile.crates.pose = std::string(id);
    return Status::Success();
}

std::string ClearPick(const Catalogue& cat, const Profile& profile, bool everything) {
    const std::string& id = profile.crates.pose;
    if (id == kRandomPose) return id;
    if (id.empty() || cat.FindPose(id) == nullptr) return {};
    return everything || profile.crates.poses.count(id) > 0 ? id : std::string();
}

std::string ClearPoseFor(const Catalogue& cat, const Profile& profile, bool everything, std::uint64_t seed) {
    const std::string pick = ClearPick(cat, profile, everything);
    if (pick != kRandomPose) return pick;
    std::vector<std::string> in;
    for (const std::string& t : WornTaunts(cat, profile, everything))
        if (!t.empty()) in.push_back(t);
    if (in.empty()) return {};
    Rng rng = Rng::Derive(seed, "clear-pose");
    const std::string& drawn = in[rng.Index(in.size())];
    return drawn == kOwnTaunt ? std::string() : drawn;
}

std::string PoseWorn(const Catalogue& cat, const Profile& profile, bool everything) {
    const std::string pick = ClearPick(cat, profile, everything);
    return pick == kRandomPose ? std::string() : pick;
}

std::pair<int, int> TauntsOwned(const Catalogue& cat, const Profile& profile) {
    int owned = 0;
    for (const Pose& p : cat.poses) owned += profile.crates.poses.count(p.id) > 0 ? 1 : 0;
    return {owned, static_cast<int>(cat.poses.size())};
}

bool GiveFree(Profile& profile, FreeReason why, std::string_view key) {
    const char* kind = why == FreeReason::Marathon ? "marathon:" : why == FreeReason::Career ? "career:" : "week:";
    const std::string full = kind + std::string(key);
    if (key.empty() || !profile.crates.free_given.insert(full).second) return false;
    ++profile.crates.free;
    return true;
}

std::string IsoWeek(std::string_view day) {
    if (day.size() < 10 || day[4] != '-' || day[7] != '-') return {};
    const auto digits = [&](std::size_t at, std::size_t n, int* out) {
        int v = 0;
        for (std::size_t i = at; i < at + n; ++i) {
            if (day[i] < '0' || day[i] > '9') return false;
            v = v * 10 + (day[i] - '0');
        }
        *out = v;
        return true;
    };
    int y = 0, m = 0, d = 0;
    if (!digits(0, 4, &y) || !digits(5, 2, &m) || !digits(8, 2, &d) || m < 1 || m > 12 || d < 1 || d > 31) return {};
    // Days from the civil epoch (Howard Hinnant's), then the ISO week: the week's Thursday decides its year.
    const auto days = [](int yy, int mm, int dd) {
        yy -= mm <= 2 ? 1 : 0;
        const int era = (yy >= 0 ? yy : yy - 399) / 400;
        const unsigned yoe = static_cast<unsigned>(yy - era * 400);
        const unsigned doy = static_cast<unsigned>((153 * (mm + (mm > 2 ? -3 : 9)) + 2) / 5 + dd - 1);
        const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + static_cast<int>(doe) - 719468;
    };
    const int z = days(y, m, d);
    const int weekday = ((z % 7) + 7 + 3) % 7;  // 0 Monday .. 6 Sunday (1970-01-01 was a Thursday)
    const int thursday = z - weekday + 3;
    // The Thursday's year.
    int ty = y;
    if (thursday < days(y, 1, 1)) ty = y - 1;
    else if (thursday >= days(y + 1, 1, 1)) ty = y + 1;
    const int week = (thursday - days(ty, 1, 1)) / 7 + 1;
    char text[16];
    std::snprintf(text, sizeof text, "%04d-W%02d", ty, week);
    return text;
}

bool MarkSeen(Profile& profile, const std::vector<std::string>& keys) {
    bool changed = false;
    for (const std::string& k : keys) changed = profile.crates.unseen.erase(k) > 0 || changed;
    return changed;
}

}  // namespace rm::crates
