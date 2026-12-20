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
        out.packs.push_back(std::move(p));
    }
    return out;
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
