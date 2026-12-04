#include "rm/missions.h"

#include <algorithm>
#include <cmath>

#include "rm/rng.h"

namespace rm {

const MissionDef* MissionsConfig::Find(std::string_view id) const {
    for (const MissionDef& m : missions) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

namespace missions {

int CountFor(const MissionDef& m, int stage, int stages) {
    if (stages <= 1 || m.count_last == m.count_first) return std::max(1, m.count_first);
    const double t = std::clamp(static_cast<double>(stage - 1) / static_cast<double>(stages - 1), 0.0, 1.0);
    return std::max(1, static_cast<int>(std::lround(m.count_first + (m.count_last - m.count_first) * t)));
}

std::string Text(const MissionDef& m, int count, std::string_view category) {
    std::string out = m.ask;
    const auto put = [&out](std::string_view key, std::string_view value) {
        for (std::size_t at = out.find(key); at != std::string::npos; at = out.find(key, at + value.size())) out.replace(at, key.size(), value);
    };
    std::string kind(category);
    std::replace(kind.begin(), kind.end(), '_', ' ');
    put("{n}", std::to_string(count));
    put("{category}", kind);
    return out;
}

double StreakMult(const MissionsConfig& c, int streak) {
    return std::min(c.streak_max, 1.0 + c.streak_step * std::max(0, streak));
}

MissionSlot SlotAt(const MissionsConfig& c, double t, double stage_seconds) {
    MissionSlot s;
    const double period = c.length + c.gap;
    if (t < c.first_at || period <= 0.0 || c.length <= 0.0) return s;
    s.index = static_cast<int>(std::floor((t - c.first_at) / period));
    s.start = c.first_at + s.index * period;
    s.end = s.start + c.length;
    s.active = t < s.end && (stage_seconds <= 0.0 || s.end <= stage_seconds + 1e-6);
    return s;
}

int SlotsIn(const MissionsConfig& c, double stage_seconds) {
    const double period = c.length + c.gap;
    if (period <= 0.0 || c.length <= 0.0 || stage_seconds < c.first_at + c.length - 1e-6) return 0;
    return static_cast<int>(std::floor((stage_seconds + 1e-6 - c.first_at - c.length) / period)) + 1;
}

namespace {

bool Carries(const MissionContext& ctx, std::string_view category) {
    return std::find(ctx.categories.begin(), ctx.categories.end(), category) != ctx.categories.end();
}

// The gun types a Category mission can ask for: those carried, the melee "category" left out.
std::vector<std::string> GunTypes(const MissionContext& ctx) {
    std::vector<std::string> out;
    for (const std::string& c : ctx.categories) {
        if (c != "melee" && std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool Done(MissionState& s, double now) {
    if (s.progress < s.target) return false;
    s.progress = s.target;
    s.done = true;
    s.done_at = now;
    return true;
}

}  // namespace

bool Possible(const MissionsConfig& c, const MissionDef& m, const MissionContext& ctx) {
    switch (m.kind) {
        case MissionKind::Category: return !GunTypes(ctx).empty();
        case MissionKind::Mixed: return GunTypes(ctx).size() + 1 >= static_cast<std::size_t>(CountFor(m, ctx.stage, ctx.stages));
        case MissionKind::Big: return ctx.big_alive;
        case MissionKind::Frozen: return ctx.cryo;
        case MissionKind::Element: return ctx.element;
        case MissionKind::Edge: return ctx.hp_fraction < c.edge_fraction;
        case MissionKind::Climb: return ctx.style && ctx.letter < c.climb_letter;
        default: return true;
    }
}

const MissionDef* Draw(const MissionsConfig& c, const MissionContext& ctx, std::uint64_t seed, int slot, std::string_view previous,
                       std::string* category) {
    std::vector<const MissionDef*> pool;
    double total = 0.0;
    // Not the last one again, unless it is the only one possible.
    for (const bool again : {false, true}) {
        for (const MissionDef& m : c.missions) {
            if (m.weight <= 0.0 || (!again && m.id == previous) || !Possible(c, m, ctx)) continue;
            pool.push_back(&m);
            total += m.weight;
        }
        if (!pool.empty()) break;
    }
    if (pool.empty() || total <= 0.0) return nullptr;
    Rng rng = Rng::Derive(seed, "mission_" + std::to_string(ctx.stage) + ":" + std::to_string(slot));
    double roll = rng.NextDouble() * total;
    const MissionDef* pick = pool.back();
    for (const MissionDef* m : pool) {
        if (roll < m->weight) {
            pick = m;
            break;
        }
        roll -= m->weight;
    }
    if (category != nullptr) {
        category->clear();
        if (pick->kind == MissionKind::Category) {
            const std::vector<std::string> types = GunTypes(ctx);
            *category = types[static_cast<std::size_t>(rng.UniformInt(0, static_cast<std::int64_t>(types.size()) - 1))];
        }
    }
    return pick;
}

void Start(MissionState& s, const MissionDef& m, int slot, int count, std::string_view category, double start, double end) {
    s.slot = slot;
    s.id = m.id;
    s.name = m.name;
    s.category = std::string(category);
    s.text = Text(m, count, category);
    s.target = m.kind == MissionKind::Climb ? 1 : std::max(1, count);
    s.progress = 0;
    s.started = start;
    s.ends = end;
    s.done = false;
    s.failed = false;
    s.last_kill = -100.0;
    s.kinds.clear();
    s.step = 0;
    ++s.given;
}

bool OnKill(const MissionsConfig& c, MissionState& s, const MissionDef& m, const MissionKill& k) {
    if (!s.Open(k.now) || s.id != m.id) return false;
    switch (m.kind) {
        case MissionKind::Kills:
            if (!m.melee || k.melee) ++s.progress;
            break;
        case MissionKind::Category:
            if (!k.melee && k.kind == s.category) ++s.progress;
            break;
        case MissionKind::Mixed: {
            const std::string kind = k.melee ? "melee" : k.kind;
            if (!kind.empty() && std::find(s.kinds.begin(), s.kinds.end(), kind) == s.kinds.end()) {
                s.kinds.push_back(kind);
                s.progress = static_cast<int>(s.kinds.size());
            }
            break;
        }
        case MissionKind::Chain:
            s.progress = k.now - s.last_kill <= c.chain_seconds ? s.progress + 1 : 1;
            s.last_kill = k.now;
            break;
        case MissionKind::Untouched: ++s.progress; break;
        case MissionKind::Big:
            if (k.big) ++s.progress;
            break;
        case MissionKind::Double:
        case MissionKind::Grenade: {
            const bool counts = m.kind == MissionKind::Double || k.grenade;
            if (!counts) break;
            if (k.now - s.last_kill <= c.double_seconds) {
                ++s.progress;
                s.last_kill = -100.0;  // a third kill starts the next pair
            } else {
                s.last_kill = k.now;
            }
            break;
        }
        case MissionKind::Frozen:
            if (k.frozen) ++s.progress;
            break;
        case MissionKind::Element:
            if (k.elemental && !k.melee) ++s.progress;
            break;
        case MissionKind::Edge:
            if (k.hp_fraction < c.edge_fraction) ++s.progress;
            break;
        case MissionKind::Climb: break;
        case MissionKind::Headshots:
            if (k.headshot) ++s.progress;
            break;
        case MissionKind::Behind:
            if (k.melee && k.behind) ++s.progress;
            break;
        case MissionKind::Showboat:
            if (k.melee) s.last_kill = k.now;
            break;
        case MissionKind::Knee:
            if (k.melee && k.knee) ++s.progress;
            break;
        case MissionKind::Combo:
            if (s.step == 0 && k.melee) s.step = 1;
            else if (s.step == 1 && k.headshot) s.step = 2;
            break;
    }
    return Done(s, k.now);
}

void OnHit(MissionState& s, const MissionDef& m, double now) {
    if (!s.Open(now) || s.id != m.id || m.kind != MissionKind::Untouched) return;
    s.failed = true;
    s.failed_at = now;
}

bool OnTaunt(const MissionsConfig& c, MissionState& s, const MissionDef& m, double now) {
    if (!s.Open(now) || s.id != m.id) return false;
    if (m.kind == MissionKind::Showboat && now - s.last_kill <= c.showboat_seconds) {
        ++s.progress;
        s.last_kill = -100.0;
    } else if (m.kind == MissionKind::Combo && s.step == 2) {
        ++s.progress;
        s.step = 0;
    }
    return Done(s, now);
}

bool OnLetter(const MissionsConfig& c, MissionState& s, const MissionDef& m, int letter, double now) {
    if (!s.Open(now) || s.id != m.id || m.kind != MissionKind::Climb) return false;
    if (letter >= c.climb_letter) s.progress = s.target;
    return Done(s, now);
}

namespace {
struct KindNameEntry {
    MissionKind kind;
    std::string_view name;
};
constexpr KindNameEntry kKindNames[] = {
    {MissionKind::Kills, "kills"},         {MissionKind::Category, "category"}, {MissionKind::Mixed, "mixed"},
    {MissionKind::Chain, "chain"},         {MissionKind::Untouched, "untouched"}, {MissionKind::Big, "big"},
    {MissionKind::Double, "double"},       {MissionKind::Frozen, "frozen"},     {MissionKind::Element, "element"},
    {MissionKind::Edge, "edge"},           {MissionKind::Climb, "climb"},       {MissionKind::Headshots, "headshots"},
    {MissionKind::Behind, "behind"},       {MissionKind::Showboat, "showboat"}, {MissionKind::Knee, "knee"},
    {MissionKind::Combo, "combo"},         {MissionKind::Grenade, "grenade"},
};
}  // namespace

std::string_view KindName(MissionKind k) {
    for (const auto& e : kKindNames) {
        if (e.kind == k) return e.name;
    }
    return "kills";
}

bool KindFromName(std::string_view name, MissionKind& out) {
    for (const auto& e : kKindNames) {
        if (e.name == name) {
            out = e.kind;
            return true;
        }
    }
    return false;
}

}  // namespace missions
}  // namespace rm
