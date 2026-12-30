#include "rm/missions.h"

#include <algorithm>
#include <cmath>
#include <utility>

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

int Marks(const MissionDef& m, int count) {
    if (m.kind == MissionKind::Climb) return 1;
    const int n = std::max(1, count);
    return m.kind == MissionKind::SharedTakedowns || m.kind == MissionKind::PairShare || m.kind == MissionKind::PairBoss ? 2 * n : n;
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

int KillsNeeded(const MissionDef& m, int count) {
    const int n = std::max(1, count);
    if (IsBossKind(m.kind) || m.kind == MissionKind::Climb) return 0;
    if (m.kind == MissionKind::PairTaunt) return 1;
    if (m.kind == MissionKind::Double || m.kind == MissionKind::Grenade || m.kind == MissionKind::Combo ||
        m.kind == MissionKind::Relay || m.kind == MissionKind::SharedTakedowns ||
        m.kind == MissionKind::PairStep || m.kind == MissionKind::PairShare) {
        return 2 * n;
    }
    return n;
}

bool Possible(const MissionsConfig& c, const MissionDef& m, const MissionContext& ctx) {
    if (IsBossKind(m.kind) != ctx.boss) return false;
    const int size = ctx.team_size ? ctx.team_size : ctx.players;
    const bool group = size == 3 || size == 4;
    if (m.kind == MissionKind::Relay || m.kind == MissionKind::SharedTakedowns || m.kind == MissionKind::DuoBurst) {
        if (!group || !ctx.TeamCards()) return false;
    } else if (IsPairKind(m.kind) && !(m.kind == MissionKind::PairTag ? ctx.TeamCards() : ctx.PairCards())) return false;
    // Leave room for unassisted finishes. Recheck a queued card against the crowd when it starts.
    if (group && ctx.enemies_left >= 0 && !ctx.style && !ctx.boss) {
        if (m.kind == MissionKind::PairTag && ctx.enemies_left < (size == 3 ? 20 : 24)) return false;
        if (ctx.enemies_left < 12 && m.seconds > 40.0) return false;
    }
    const int count = CountFor(m, ctx.stage, ctx.stages);
    if (ctx.enemies_left >= 0 && KillsNeeded(m, count) > ctx.enemies_left) return false;
    switch (m.kind) {
        case MissionKind::BossBurst: return ctx.boss_hp * 100.0 > static_cast<double>(count);
        case MissionKind::PairBoss: return ctx.boss_hp * 100.0 > 2.0 * static_cast<double>(count);
        case MissionKind::BossMixed:
            return GunTypes(ctx).size() + (ctx.melee_reaches ? 1u : 0u) + (ctx.grenades ? 1u : 0u) >= static_cast<std::size_t>(count);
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
    // Two players: one of the cards for two `pair_share` of the time (the user: "coming up beside the usual ones, about one
    // in three"), whatever their number; never drawn among the usual ones.
    bool pair = false;
    if (ctx.TeamCards()) {
        Rng dice = Rng::Derive(seed, "pair_" + std::to_string(ctx.stage) + ":" + std::to_string(slot));
        pair = dice.NextDouble() < c.bonus_time.pair_share;
    }
    std::vector<const MissionDef*> pool;
    double total = 0.0;
    // Not the last one again, unless it is the only one possible; of the kind drawn (for two or not), else of the other.
    for (const auto& [sort, again] : {std::pair{pair, false}, std::pair{!pair, false}, std::pair{pair, true}, std::pair{!pair, true}}) {
        for (const MissionDef& m : c.missions) {
            if (m.weight <= 0.0 || IsPairKind(m.kind) != sort || (!again && m.id == previous) || !Possible(c, m, ctx)) continue;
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
    s.target = Marks(m, count);
    s.progress = 0;
    s.started = start;
    s.ends = end;
    s.done = false;
    s.failed = false;
    s.last_kill = -100.0;
    s.kinds.clear();
    s.step = 0;
    s.amount = 0.0;
    s.boss_hp = -1.0;
    s.boss_hp_max = 0.0;
    s.seat_amount = {};
    s.burst_hits = {};
    s.burst_last = {};
    s.contributor = s.helper = -1;
    s.credit_at = -100.0;
    s.seat_at = {-100.0, -100.0};
    s.by = -1;
    ++s.given;
}

namespace {
// BossBurst: all the health the boss had left when last read, lost at once.
void TakeTheRest(MissionState& s) {
    if (!(s.boss_hp > 0.0) || !(s.boss_hp_max > 0.0)) return;
    s.amount += 100.0 * s.boss_hp / s.boss_hp_max;
    s.boss_hp = 0.0;
    s.progress = static_cast<int>(std::floor(s.amount + 1e-6));
}

// PairShare, PairBoss: the marks both players filled, each at most half of them.
void CountShares(MissionState& s) {
    const double each = s.target / 2;
    s.progress = 0;
    for (const double n : s.seat_amount) s.progress += static_cast<int>(std::floor(std::min(each, n) + 1e-6));
}

std::size_t PairSeat(int seat) { return seat == 1 ? 1u : 0u; }

// PairStep, PairTaunt: `seat` did its part now; with the other's within `seconds`, both are used up.
bool Together(MissionState& s, int seat, double now, double seconds) {
    const std::size_t me = PairSeat(seat);
    s.seat_at[me] = now;
    if (now - s.seat_at[1 - me] > seconds) return false;
    s.seat_at = {-100.0, -100.0};
    return true;
}
}  // namespace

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
        case MissionKind::BossBurst:  // the blow that brings it down takes all it had left
            if (k.boss) TakeTheRest(s);
            break;
        case MissionKind::PairTag:
            if (k.seat >= 0 && k.seat < 4) {
                const unsigned others = k.hurt_by & 0xFu & ~(1u << k.seat);
                if (!others) break;
                s.helper = k.helper;
                if (s.helper < 0 || s.helper >= 4 || !(others & (1u << s.helper))) {
                    s.helper = 0;
                    while (!(others & (1u << s.helper))) ++s.helper;
                }
                s.contributor = k.seat;
                s.credit_at = k.now;
                ++s.progress;
            }
            break;
        case MissionKind::Relay:
            if (k.seat < 0 || k.seat >= 4 || !(k.standing & (1u << k.seat))) break;
            if (s.contributor >= 0 && k.seat != s.contributor && (k.standing & (1u << s.contributor)) &&
                k.now - s.last_kill <= c.bonus_time.step_seconds) {
                ++s.progress;
                s.contributor = -1;  // consume both kills
            } else {
                s.contributor = k.seat;
                s.last_kill = k.now;
            }
            break;
        case MissionKind::SharedTakedowns: {
            if (k.seat < 0 || k.seat >= 4 || !(k.standing & (1u << k.seat))) break;
            ++s.seat_amount[k.seat];
            int best = 0, second = 0;
            for (int seat = 0; seat < 4; ++seat) {
                if (!(k.standing & (1u << seat))) continue;
                const int n = std::min(s.target / 2, static_cast<int>(s.seat_amount[seat]));
                second = std::max(second, std::min(best, n));
                best = std::max(best, n);
            }
            s.progress = best + second;
            break;
        }
        case MissionKind::DuoBurst:
            break;
        case MissionKind::PairStep:
            if (Together(s, k.seat, k.now, c.bonus_time.step_seconds)) ++s.progress;
            break;
        case MissionKind::PairShare:
            s.seat_amount[PairSeat(k.seat)] += 1.0;
            CountShares(s);
            break;
        case MissionKind::PairTaunt:
        case MissionKind::PairBoss:
        case MissionKind::BossUntouched:
        case MissionKind::BossMixed:
        case MissionKind::BossTaunt: break;
    }
    return Done(s, k.now);
}

void OnHit(MissionState& s, const MissionDef& m, double now) {
    if (!s.Open(now) || s.id != m.id) return;
    if (m.kind == MissionKind::BossTaunt) {  // the seconds after the taunt start over with another taunt
        s.step = 0;
        s.progress = 0;
        return;
    }
    if (m.kind != MissionKind::Untouched && m.kind != MissionKind::BossUntouched) return;
    s.failed = true;
    s.failed_at = now;
}

bool OnBossHurt(MissionState& s, const MissionDef& m, int seat, double percent, double now) {
    if (!s.Open(now) || s.id != m.id || !(percent > 0.0) || seat < 0 || seat >= 4) return false;
    if (m.kind == MissionKind::DuoBurst) {
        int pair = 0;
        for (int a = 0; a < 3; ++a) for (int b = a + 1; b < 4; ++b, ++pair) {
            if ((seat != a && seat != b) || s.burst_last[pair] == seat + 1) continue;
            s.burst_last[pair] = static_cast<std::uint8_t>(seat + 1);
            if (++s.burst_hits[pair] > s.progress) {
                s.progress = s.burst_hits[pair];
                s.contributor = seat;
            }
        }
        return Done(s, now);
    }
    if (m.kind != MissionKind::PairBoss || seat >= 2) return false;
    s.seat_amount[PairSeat(seat)] += percent;
    CountShares(s);
    return Done(s, now);
}

bool OnBossHit(MissionState& s, const MissionDef& m, std::string_view kind, double now) {
    if (!s.Open(now) || s.id != m.id || m.kind != MissionKind::BossMixed || kind.empty()) return false;
    if (std::find(s.kinds.begin(), s.kinds.end(), kind) != s.kinds.end()) return false;
    s.kinds.emplace_back(kind);
    s.progress = static_cast<int>(s.kinds.size());
    return Done(s, now);
}

bool OnBossTick(MissionState& s, const MissionDef& m, double now, double hp, double hp_max) {
    if (s.id.empty() || s.id != m.id || s.done || s.failed) return false;
    if (m.kind == MissionKind::BossUntouched) {
        s.progress = std::max(0, static_cast<int>(std::floor(now - s.started + 1e-6)));
        return Done(s, now);
    }
    if (m.kind == MissionKind::BossTaunt) {
        if (s.step != 1) return false;
        s.progress = std::max(0, static_cast<int>(std::floor(now - s.last_kill + 1e-6)));
        return Done(s, now);
    }
    if (m.kind != MissionKind::BossBurst || now >= s.ends || !(hp_max > 0.0)) return false;
    // Only what it lost counts: a health refilled (a second phase) or given its arena's own (another most) is a new start.
    if (s.boss_hp >= 0.0 && s.boss_hp_max == hp_max && hp < s.boss_hp) s.amount += 100.0 * (s.boss_hp - hp) / hp_max;
    s.boss_hp = std::max(0.0, hp);
    s.boss_hp_max = hp_max;
    s.progress = static_cast<int>(std::floor(s.amount + 1e-6));
    return Done(s, now);
}

bool OnBossDown(MissionState& s, const MissionDef& m, double now) {
    if (s.id.empty() || s.id != m.id || s.done || s.failed || m.kind != MissionKind::BossBurst) return false;
    TakeTheRest(s);
    return Done(s, now);
}

void Hold(MissionState& s, const MissionDef& m, double seconds) {
    if (s.id.empty() || s.id != m.id || s.done || s.failed || !IsBossKind(m.kind) || !(seconds > 0.0)) return;
    s.started += seconds;
    s.ends += seconds;
    s.last_kill += seconds;  // Show Off's seconds after the taunt
}

bool OnTaunt(const MissionsConfig& c, MissionState& s, const MissionDef& m, double now, double boss_meters, int seat,
             double partner_meters) {
    if (!s.Open(now) || s.id != m.id) return false;
    if (m.kind == MissionKind::Showboat && now - s.last_kill <= c.showboat_seconds) {
        ++s.progress;
        s.last_kill = -100.0;
    } else if (m.kind == MissionKind::Combo && s.step == 2) {
        ++s.progress;
        s.step = 0;
    } else if (m.kind == MissionKind::BossTaunt) {
        if (s.step == 0 && boss_meters >= 0.0 && boss_meters <= c.bonus_time.boss_taunt_meters) {
            s.step = 1;
            s.by = seat;
            s.last_kill = now;
            s.ends = std::max(s.ends, now + static_cast<double>(s.target));  // a taunt in time keeps its seconds
        }
        return false;
    } else if (m.kind == MissionKind::PairTaunt) {
        // The distance at the second taunt; one too far from the other is the first of the next try.
        const bool near = partner_meters >= 0.0 && partner_meters <= c.bonus_time.high_five_meters;
        if (!near) s.seat_at[1 - PairSeat(seat)] = -100.0;
        if (Together(s, seat, now, c.bonus_time.high_five_seconds)) ++s.progress;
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
    {MissionKind::BossBurst, "boss_burst"}, {MissionKind::BossUntouched, "boss_untouched"}, {MissionKind::BossMixed, "boss_mixed"},
    {MissionKind::BossTaunt, "boss_taunt"}, {MissionKind::PairTag, "pair_tag"}, {MissionKind::PairStep, "pair_step"},
    {MissionKind::Relay, "relay"}, {MissionKind::SharedTakedowns, "shared_takedowns"}, {MissionKind::DuoBurst, "duo_burst"},
    {MissionKind::PairShare, "pair_share"}, {MissionKind::PairTaunt, "pair_taunt"}, {MissionKind::PairBoss, "pair_boss"},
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
