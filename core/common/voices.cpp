#include "rm/voices.h"

#include <algorithm>
#include <cmath>

namespace rm::voices {
namespace {

constexpr std::array<std::string_view, kMomentCount> kIds = {"greet", "buy",   "sell",  "refine", "broke", "leave", "arena",
                                                            "combo", "boss",  "clear", "won",    "over",  "rank"};

std::string Text(const nlohmann::json& j, const char* key, std::string fallback = {}) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::move(fallback);
}

void Note(std::string* error, const std::string& why) {
    if (error == nullptr) return;
    if (!error->empty()) *error += "; ";
    *error += why;
}

bool Has(const nlohmann::json* obj, const std::string& key) {
    if (obj == nullptr || !obj->is_object()) return false;
    const auto it = obj->find(key);
    return it != obj->end() && it->is_object();
}

// The files a pack's "lines" and "recordings" list, as make_voices.py's pack_files() makes them: a list moment's take per
// line; a numbered moment's by its pattern (a made voice) or by a recording, its own or the one for every number.
void ListFiles(const nlohmann::json& pj, const Catalog& c, Pack& p) {
    const auto lines = pj.find("lines"), recs = pj.find("recordings");
    const nlohmann::json* said = lines != pj.end() && lines->is_object() ? &*lines : nullptr;
    const nlohmann::json* recorded = recs != pj.end() && recs->is_object() ? &*recs : nullptr;
    p.listed = said != nullptr || recorded != nullptr;
    if (!p.listed) return;
    const auto voice = pj.find("voice");
    const bool made = voice == pj.end() || !voice->is_object() || Text(*voice, "model", "kokoro") == "kokoro";
    for (int i = 0; i < kMomentCount; ++i) {
        const Moment m = static_cast<Moment>(i);
        if (KindOf(m) != p.kind) continue;
        const std::string id(MomentId(m));
        const nlohmann::json* own = nullptr;
        if (said != nullptr) {
            if (const auto it = said->find(id); it != said->end()) own = &*it;
        }
        const auto add = [&](const std::string& take, bool line) {
            const std::string key = id + "/" + take;
            if ((line && made) || Has(recorded, key) || (Numbered(m) && Has(recorded, id + "/each"))) p.files.insert(key);
        };
        if (!Numbered(m)) {
            for (std::size_t n = 1; own != nullptr && own->is_array() && n <= own->size(); ++n) add(std::to_string(n), true);
            continue;
        }
        const bool pattern = own != nullptr && own->is_object();
        for (const std::string& take : NumberedTakes(c, m)) {
            const bool said_itself = m == Moment::Rank || take == "endless";  // a line of its own, not the pattern's
            add(take, pattern && (!said_itself || !Text(*own, take.c_str()).empty()));
        }
    }
}

}  // namespace

std::string_view MomentId(Moment m) {
    const int i = static_cast<int>(m);
    return i >= 0 && i < kMomentCount ? kIds[static_cast<std::size_t>(i)] : std::string_view();
}

std::optional<Moment> MomentFromId(std::string_view id) {
    for (int i = 0; i < kMomentCount; ++i) {
        if (kIds[static_cast<std::size_t>(i)] == id) return static_cast<Moment>(i);
    }
    return std::nullopt;
}

Kind KindOf(Moment m) { return static_cast<int>(m) <= static_cast<int>(Moment::Leave) ? Kind::Merchant : Kind::Announcer; }

std::string_view KindId(Kind k) { return k == Kind::Merchant ? "merchant" : "announcer"; }

std::optional<Kind> KindFromId(std::string_view id) {
    if (id == "merchant") return Kind::Merchant;
    if (id == "announcer") return Kind::Announcer;
    return std::nullopt;
}

bool Numbered(Moment m) { return m == Moment::Arena || m == Moment::Combo || m == Moment::Rank; }

bool Pack::Heard(Moment m, std::string_view take) const {
    const std::string moment(MomentId(m));
    const std::string key = moment + "/" + std::string(take);
    return off.count(moment) == 0 && off.count(key) == 0 && (!listed || files.count(key) > 0);
}

bool Pack::Silent(Moment m) const {
    const std::string moment(MomentId(m));
    if (off.count(moment) > 0) return true;
    if (!listed) return false;  // its folder says
    const std::string prefix = moment + "/";
    for (auto it = files.lower_bound(prefix); it != files.end() && it->compare(0, prefix.size(), prefix) == 0; ++it) {
        if (off.count(*it) == 0) return false;
    }
    return true;
}

const Pack* Catalog::Find(std::string_view id) const {
    for (const Pack& p : packs) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const Pack* Catalog::Starter(Kind k) const {
    for (const Pack& p : packs) {
        if (p.kind == k && p.starter) return &p;
    }
    for (const Pack& p : packs) {
        if (p.kind == k && p.price <= 0) return &p;
    }
    return nullptr;
}

Catalog ParseCatalog(const nlohmann::json& json, std::string* error) {
    Catalog out;
    if (error != nullptr) error->clear();
    const auto list = json.find("packs");
    if (!json.is_object() || list == json.end() || !list->is_array()) {
        Note(error, "no \"packs\" list");
        return out;
    }
    if (const auto n = json.find("arena_max"); n != json.end() && n->is_number_integer()) out.arena_max = std::clamp(n->get<int>(), 1, 99);
    if (const auto m = json.find("combo_marks"); m != json.end() && m->is_array()) {
        out.combo_marks.clear();
        for (const nlohmann::json& v : *m) {
            if (v.is_number_integer() && v.get<int>() > 0) out.combo_marks.push_back(v.get<int>());
        }
        std::sort(out.combo_marks.begin(), out.combo_marks.end());
        out.combo_marks.erase(std::unique(out.combo_marks.begin(), out.combo_marks.end()), out.combo_marks.end());
    }
    std::vector<std::pair<std::string, std::string>> standIns;  // a starter turned off and who takes its place
    for (const nlohmann::json& pj : *list) {
        if (!pj.is_object()) continue;
        Pack p;
        p.id = Text(pj, "id");
        if (p.id.empty() || p.id.find_first_of("/\\:. ") != std::string::npos || out.Find(p.id) != nullptr) {
            Note(error, "a pack without a usable id");
            continue;
        }
        const auto kind = KindFromId(Text(pj, "kind"));
        if (!kind) {
            Note(error, p.id + ": its kind is not merchant or announcer");
            continue;
        }
        p.kind = *kind;
        p.name = Text(pj, "name", p.id);
        p.who = Text(pj, "who");
        p.color = Text(pj, "color", "#C9A227");
        if (const auto v = pj.find("price"); v != pj.end() && v->is_number_integer()) p.price = std::max<std::int64_t>(0, v->get<std::int64_t>());
        if (const auto v = pj.find("starter"); v != pj.end() && v->is_boolean()) p.starter = v->get<bool>();
        if (const auto v = pj.find("off_lines"); v != pj.end() && v->is_array()) {
            for (const nlohmann::json& line : *v) {
                if (line.is_string()) p.off.insert(line.get<std::string>());
            }
        }
        ListFiles(pj, out, p);
        if (const auto v = pj.find("off"); v != pj.end() && ((v->is_string() && !v->get_ref<const std::string&>().empty()) || (v->is_boolean() && v->get<bool>()))) {
            out.off.push_back(p.id);
            if (p.starter) standIns.emplace_back(p.id, v->is_string() ? v->get<std::string>() : std::string());
        }
        out.packs.push_back(std::move(p));
    }
    // The packs turned off leave only now: their ids stay taken, and a stand-in may be listed after the one it replaces.
    const auto isOff = [&](const std::string& id) { return std::find(out.off.begin(), out.off.end(), id) != out.off.end(); };
    for (const auto& [id, in] : standIns) {
        const Kind kind = out.Find(id)->kind;
        Pack* next = nullptr;
        for (Pack& p : out.packs) {  // the one named; else a free one, else the first there is: the kind keeps a voice
            if (p.kind != kind || isOff(p.id)) continue;
            if (p.id == in) {
                next = &p;
                break;
            }
            if (next == nullptr || (next->price > 0 && p.price <= 0)) next = &p;
        }
        if (next == nullptr || next->id != in) Note(error, id + " is off and " + (in.empty() ? "nobody" : in) + " takes its place");
        if (next == nullptr) continue;
        next->starter = true;
        next->price = 0;  // everyone's, while it stands in
    }
    out.packs.erase(std::remove_if(out.packs.begin(), out.packs.end(), [&](const Pack& p) { return isOff(p.id); }), out.packs.end());
    return out;
}

std::vector<std::string> NumberedTakes(const Catalog& c, Moment m) {
    std::vector<std::string> out;
    if (m == Moment::Arena) {
        for (int n = 1; n <= c.arena_max + 1; ++n) out.push_back(ArenaTake(n, c.arena_max));
    } else if (m == Moment::Combo) {
        for (const int mark : c.combo_marks) out.push_back(std::to_string(mark));
    } else if (m == Moment::Rank) {
        out = {RankTake('S', false), RankTake('S', true)};
    }
    return out;
}

std::optional<Moment> SampleMoment(const Pack& p) {
    for (int i = 0; i < kMomentCount; ++i) {
        const Moment m = static_cast<Moment>(i);
        if (KindOf(m) == p.kind && !p.Silent(m)) return m;
    }
    return std::nullopt;
}

std::string ArenaTake(int arena, int arena_max) {
    if (arena < 1) return {};
    if (arena > arena_max) return "endless";
    char name[8];
    std::snprintf(name, sizeof(name), "%02d", arena);
    return name;
}

int ComboMark(int before, int now, const std::vector<int>& marks) {
    int hit = 0;
    for (const int m : marks) {
        if (before < m && m <= now) hit = std::max(hit, m);
    }
    return hit;
}

std::string RankTake(char letter, bool plus) {
    if (letter != 'S') return {};
    return plus ? "S_plus" : "S";
}

bool Owns(const Pack& p, const StringSet& owned, bool everything_unlocked) {
    return p.price <= 0 || everything_unlocked || owned.count(p.id) > 0;
}

const Pack* Active(const Catalog& c, Kind kind, std::string_view picked, const StringSet& owned, bool everything_unlocked) {
    if (const Pack* p = c.Find(picked); p != nullptr && p->kind == kind && Owns(*p, owned, everything_unlocked)) return p;
    return c.Starter(kind);
}

std::string StampWords(Moment m, int number, bool plus) {
    switch (m) {
        case Moment::Arena: return number > 0 ? "ARENA " + std::to_string(number) : std::string("ARENA");
        case Moment::Combo: return std::to_string(number) + " COMBO";
        case Moment::Boss: return "WARNING";
        case Moment::Clear: return "ARENA CLEAR";
        case Moment::Won: return "RUN COMPLETE";
        case Moment::Over: return "RUN OVER";
        case Moment::Rank: return plus ? "RATED S+" : "RATED S";
        default: return {};
    }
}

bool Speaks(Moment m, bool style_run, int volume) {
    if (volume <= 0) return false;
    return !(style_run && KindOf(m) == Kind::Announcer);
}

double VolumeGain(int volume) {
    // 10 lifts a clip's -1 dBFS peak to just under full scale; 7 (the default) is about Wesker's calls' 0.85 less a little.
    const double v = std::clamp(volume, 0, kVolumeMax) / static_cast<double>(kVolumeMax);
    return 1.1 * std::pow(v, 1.2);
}

bool Caller::Greet(long long visit, double now) {
    if (visit == greeted) return false;
    greeted = visit;
    merchant_at = now;
    return true;
}

int Caller::Pick(Moment m, int takes, std::uint32_t roll) {
    const int i = static_cast<int>(m);
    if (takes <= 0 || i < 0 || i >= kMomentCount) return -1;
    int& seen = last[static_cast<std::size_t>(i)];
    int pick = static_cast<int>(roll % static_cast<std::uint32_t>(takes));
    if (takes > 1 && pick + 1 == seen) pick = (pick + 1 + static_cast<int>((roll / static_cast<std::uint32_t>(takes)) % static_cast<std::uint32_t>(takes - 1))) % takes;
    seen = pick + 1;
    return pick;
}

}  // namespace rm::voices
