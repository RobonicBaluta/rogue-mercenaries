#include "rm/director.h"

#include <algorithm>
#include <cmath>

namespace rm {
namespace {

constexpr double kSpawnInterval = 0.6;   // seconds between two spawns of a refill
constexpr double kGuardRetrySeconds = 2.0;  // a refused guard's next try (its spot may be busy for a moment)
constexpr int kMaxPointFailures = 3;     // a point that failed this often is skipped
constexpr int kWaterStuck = 2;           // this many of the water's own never got out: the rest of the arena comes on foot
constexpr double kSameLevel = 150.0;     // engine units of height: the player's level

double DistanceSq(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    const double dx = a[0] - b[0];
    const double dy = a[1] - b[1];
    const double dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

// A boss arena's one roster entry: the boss's class with the weapon and profiles the map's own roster gives that class. A
// champion fight's heavyweight is one of its map's specials, and the Gatling Majini holds its gatling only through its
// profile's arm (0x7015D); as a bare class it came empty-handed (MrPatriot's report "Gatless Majini Champion",
// 2026-12-11). A story boss's class is in no roster: its bare class, as before.
MapEnemy BossEntry(const std::string& unit_class, const std::vector<MapEnemy>& roster) {
    MapEnemy boss;
    boss.unit_class = unit_class;
    for (const MapEnemy& e : roster) {
        if (e.unit_class != unit_class) continue;
        boss.arms = e.arms;
        boss.profiles = e.profiles;
        boss.montages = e.montages;
        break;
    }
    return boss;
}

}  // namespace

// Writes `value` as the field `name` of `fields` (over one already there).
static void SetField(SpawnFields& fields, const std::string& name, double value) {
    for (auto& [n, v] : fields) {
        if (n == name) {
            v = value;
            return;
        }
    }
    fields.emplace_back(name, value);
}

int ThreatTable::Weapon(std::int64_t arm) const {
    if (arm < 0) return none;
    if ((arm & ~std::int64_t{0xFF}) != 0x70100) return fallback;
    const int nn = static_cast<int>(arm & 0xFF);
    if (nn == 0) return none;
    const auto it = weapons.find(nn);
    return it != weapons.end() ? it->second : fallback;
}

int ThreatTable::Class(const std::string& unit_class) const {
    const auto it = classes.find(unit_class);
    return it != classes.end() ? it->second : fallback;
}

int ThreatTable::Of(const MapEnemy& enemy, std::int64_t arm) const { return std::max(Class(enemy.unit_class), Weapon(arm)); }

std::vector<std::pair<int, double>> ThreatTable::Variants(const MapEnemy& enemy) const {
    std::vector<std::pair<int, double>> out;
    if (!enemy.profiles.empty()) {
        for (const EnemyProfile& p : enemy.profiles) out.emplace_back(Of(enemy, ProfileArm(p)), std::max(0.0, p.weight));
    } else if (!enemy.arms.empty()) {
        for (const std::int64_t arm : enemy.arms) out.emplace_back(Of(enemy, arm), 1.0);
    } else {
        out.emplace_back(Of(enemy, -1), 1.0);
    }
    return out;
}

double ThreatTable::ClassWeight(const std::string& unit_class, int level) const {
    const auto it = class_weight.find(unit_class);
    if (it == class_weight.end() || level <= 0 || static_cast<std::size_t>(level) > it->second.size()) return 1.0;
    return std::max(0.0, it->second[static_cast<std::size_t>(level - 1)]);
}

int ThreatTable::Lowest(const MapEnemy& enemy) const {
    int lowest = 0;
    for (const auto& [threat, weight] : Variants(enemy)) {
        if (weight > 0.0 && (lowest == 0 || threat < lowest)) lowest = threat;
    }
    return lowest;
}

int ThreatTable::Lowest(const MapDef& map) const {
    if (map.boss) return 0;
    int lowest = 0, lowestAny = 0;
    for (const MapEnemy& e : map.roster) {
        if (e.weight <= 0.0 || e.share > 0.0) continue;
        const int t = Lowest(e);
        if (t <= 0) continue;
        if (lowestAny == 0 || t < lowestAny) lowestAny = t;
        if (!e.special && (lowest == 0 || t < lowest)) lowest = t;
    }
    return lowest > 0 ? lowest : lowestAny;  // a roster of specials only: they are its normal enemies
}

std::int64_t ProfileArm(const EnemyProfile& profile) {
    for (const auto& [name, value] : profile.fields) {
        if (name == "arm") return static_cast<std::int64_t>(value);
    }
    return -1;
}

Director::Director(const MapDef& map, int budget, int tier, std::uint64_t seed, ArenaThreat threat)
    : map_(map), budget_(std::max(0, budget)), tier_(std::max(1, tier)), threat_(std::move(threat)), rng_(seed),
      plaga_rng_(Rng::Derive(seed, "director_plagas")), variant_rng_(Rng::Derive(seed, "director_variants")),
      water_rng_(Rng::Derive(seed, "director_water")),
      point_failures_(map.points.size(), 0) {
    if (map_.boss) {
        // The boss alone: the roster becomes it (with the map's own entry for its class: BossEntry), and its death is the
        // whole budget. The map's roster is kept for a boss put in its place (ReplaceBoss).
        own_roster_ = std::move(map_.roster);
        map_.roster = {BossEntry(map_.boss->unit_class, own_roster_)};
        map_.roster.front().form = map_.boss->form;
        budget_ = 1;
        threat_.level = 0;
    }
    if (threat_.level > 0) pick_level_ = std::max(threat_.level, threat_.table.Lowest(map_));
}

double Director::Share(const MapEnemy& enemy) const {
    if (pick_level_ <= 0) return 1.0;
    double total = 0.0, allowed = 0.0;
    for (const auto& [threat, weight] : threat_.table.Variants(enemy)) {
        total += weight;
        if (Fits(threat)) allowed += weight;
    }
    return total > 0.0 ? allowed / total : 0.0;
}

void Director::RollPlagaAndVariant(const MapEnemy& enemy, SpawnRequest& r) {
    // A mod's own enemy (a Zealot among the Majini, rm/project_bingo.h) is as its mod made it.
    if (!enemy.form.empty()) return;
    // Two draws each whatever the outcome, so one spawn's plaga never moves the next one's variant.
    if (!threat_.plaga_forms.empty() && threat_.plaga_carriers.count(enemy.unit_class) != 0) {
        const bool carries = plaga_rng_.NextDouble() < threat_.plaga_chance;
        const int form = threat_.plaga_forms[plaga_rng_.Index(threat_.plaga_forms.size())];
        r.plaga = carries ? form : 0;
        SetField(r.fields, "plaga", static_cast<double>(r.plaga));
    }
    if (threat_.variants.empty() || enemy.special || !r.elite.empty()) return;
    std::vector<const ArenaThreat::Variant*> fits;
    for (const ArenaThreat::Variant& v : threat_.variants) {
        if (v.classes.count(enemy.unit_class) != 0) fits.push_back(&v);
    }
    if (fits.empty()) return;
    const bool is = variant_rng_.NextDouble() < threat_.variant_chance;
    const ArenaThreat::Variant* kind = fits[variant_rng_.Index(fits.size())];
    if (!is) return;
    r.variant = kind->id;
    for (const auto& [name, value] : kind->fields) {
        SetField(r.fields, name, value);
        if (name == "arm") r.arm = static_cast<std::int64_t>(value);
    }
}

bool Director::FromWater(const MapEnemy& enemy, const std::vector<PlayerSpot>& players, SpawnRequest& r) {
    if (!map_.water || map_.boss || enemy.special || enemy.ground || water_stuck_ >= kWaterStuck) return false;
    const MapDef::Water& water = *map_.water;
    if (std::find(water.classes.begin(), water.classes.end(), enemy.unit_class) == water.classes.end()) return false;
    std::vector<int> free;
    for (int i = 0; i < static_cast<int>(water.points.size()); ++i) {
        if (i != last_water_ && !NearAPlayer(water.points[static_cast<std::size_t>(i)], players)) free.push_back(i);
    }
    const bool is = water_rng_.NextDouble() < water.share;
    if (!is || free.empty()) return false;
    last_water_ = free[water_rng_.Index(free.size())];
    r.pos = water.points[static_cast<std::size_t>(last_water_)];
    if (water.attribute != 0) {
        std::int64_t bits = 0;
        for (const auto& [name, value] : r.fields) {
            if (name == "attribute") bits = static_cast<std::int64_t>(value);
        }
        SetField(r.fields, "attribute", static_cast<double>(bits | water.attribute));
    }
    water_tickets_.insert(r.ticket);
    return true;
}

const MapEnemy* Director::PickEnemy(bool skipGround) {
    std::vector<const MapEnemy*> pool;
    std::vector<double> weights;
    // Normal enemies at this tier; failing that, any tier; a roster of specials only, as normal.
    constexpr std::pair<bool, bool> kPasses[] = {{true, false}, {false, false}, {true, true}, {false, true}};
    for (const auto& [tierGate, withSpecial] : kPasses) {
        if (skipGround && withSpecial) break;  // in a dog's place a regular one only, never an uncapped special
        double others = 0.0;  // the weight of those without a share of their own (MapEnemy::share)
        for (const MapEnemy& e : map_.roster) {
            if ((tierGate && e.min_tier > tier_) || e.weight <= 0.0 || (e.special && !withSpecial)) continue;
            if (unavailable_.count(e.unit_class) != 0 || (skipGround && e.ground)) continue;
            if (!e.special && e.max_alive > 0 && Active(&e) >= e.max_alive) continue;  // its cap alive already
            if (AtClassCap(e.unit_class)) continue;  // its most this arena (the Reapers' one)
            const double share = Share(e);
            if (share <= 0.0) continue;
            pool.push_back(&e);
            weights.push_back(e.weight * share * threat_.table.ClassWeight(e.unit_class, threat_.level));
            if (e.share <= 0.0) others += weights.back();
        }
        // One with a share of its own: that share of the picks beside the others; with none of them to stand beside, none.
        for (std::size_t i = 0; i < pool.size();) {
            const double s = std::min(pool[i]->share, 0.9);
            if (pool[i]->share <= 0.0) {
                ++i;
            } else if (others > 0.0) {
                weights[i++] = others * s / (1.0 - s);
            } else {
                pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(i));
                weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        if (!pool.empty()) break;
    }
    if (pool.empty()) return nullptr;
    const std::size_t i = rng_.WeightedIndex(weights);
    return i < pool.size() ? pool[i] : pool.front();
}

int Director::Active(const MapEnemy* enemy) const {
    int n = 0;
    for (const auto& [ticket, e] : ticket_enemy_) n += e == enemy ? 1 : 0;
    return n;
}

double Director::Elapsed() const { return first_tick_ >= 0.0 ? std::max(0.0, last_now_ - first_tick_) : 0.0; }

const MapEnemy* Director::PickSpecial() {
    // A timed arena (a style stage) lets them in after their share of its time; any other after their share of the budget.
    if (threat_.timed_seconds > 0.0 ? Elapsed() < map_.special_after * threat_.timed_seconds
                                    : static_cast<double>(dead_) < map_.special_after * static_cast<double>(budget_)) {
        return nullptr;
    }
    // With a threat level: none before specials_from, one more alive per level above it.
    const bool byThreat = threat_.level > 0;
    if (byThreat && threat_.level < threat_.specials_from) return nullptr;
    int specials = 0;
    // A pack (an entry kept more than one at a time: Ascension's Licker packs) counts once, however many of it are out.
    std::set<const MapEnemy*> packs;
    for (const auto& [ticket, e] : ticket_enemy_) {
        if (!e->special) continue;
        if (e->max_alive > 1 ? packs.insert(e).second : true) ++specials;
    }
    const int extra = byThreat ? threat_.level - threat_.specials_from : tier_ - 1;
    // At the cap only a pack already out fills up (the rest of the Lickers).
    const bool atCap = specials >= std::max(1, map_.max_specials) + extra;
    if (atCap && packs.empty()) return nullptr;
    std::vector<const MapEnemy*> pool;
    std::vector<double> weights;
    for (const MapEnemy& e : map_.roster) {
        if (!e.special || e.min_tier > tier_ || Active(&e) >= std::max(1, e.max_alive)) continue;
        if (atCap && packs.count(&e) == 0) continue;
        if (byThreat && threat_.table.Lowest(e) > threat_.level) continue;
        if (unavailable_.count(e.unit_class) != 0 || AtClassCap(e.unit_class)) continue;
        pool.push_back(&e);
        weights.push_back(std::max(e.weight, 0.001) * threat_.table.ClassWeight(e.unit_class, threat_.level));
    }
    if (pool.empty()) return nullptr;
    const std::size_t i = rng_.WeightedIndex(weights);
    return i < pool.size() ? pool[i] : pool.front();
}

const std::vector<std::array<double, 3>>& Director::PickChests(int count) {
    std::vector<std::array<double, 3>> pool = map_.chests;
    rng_.Shuffle(pool);
    pool.resize(std::min(pool.size(), static_cast<std::size_t>(std::max(0, count))));
    chests_ = std::move(pool);
    return chests_;
}

const std::vector<std::array<double, 3>>& Director::PickHourglasses(int count, std::uint64_t seed, bool near_start,
                                                                    const std::vector<std::array<double, 3>>& taken,
                                                                    const std::vector<std::array<double, 3>>& arrivals) {
    using Spot = std::array<double, 3>;
    constexpr double kFromStart = 600.0;      // "never right at your start" (engine units, 100 a metre)
    constexpr double kNearStart = 400.0;      // a boss's: near it, still not under the player's feet
    constexpr double kFromChest = 500.0;      // a point of the map's own ground, from a chest or anything else there
    constexpr double kApart = 1500.0;         // between two of them, while the map allows it
    hourglasses_.clear();
    if (count <= 0) return hourglasses_;
    const auto within = [](const std::vector<Spot>& list, const Spot& p, double d) {
        return std::any_of(list.begin(), list.end(), [&](const Spot& s) { return DistanceSq(s, p) < d * d; });
    };
    const double least = near_start ? kNearStart : kFromStart;
    // Where the players begin: the map's starts (player 2's too, split screen's), else where they were seen to stand.
    std::vector<Spot> starts;
    if (map_.start) starts.push_back(*map_.start);
    if (map_.start2) starts.push_back(*map_.start2);
    if (!map_.start) starts.insert(starts.end(), arrivals.begin(), arrivals.end());
    const std::optional<Spot> start = map_.start ? map_.start : arrivals.empty() ? std::nullopt : std::optional<Spot>(arrivals.front());
    const auto clear = [&](const Spot& p) { return !within(starts, p, least); };
    std::vector<Spot> free;
    std::size_t open = 0;  // the chest spots nothing stands on, the one at the start included
    for (const Spot& p : map_.chests) {
        if (within(chests_, p, 100.0) || within(taken, p, 100.0)) continue;
        ++open;
        if (clear(p)) free.push_back(p);
    }
    std::vector<Spot> ground;
    for (const Spot& p : map_.points) {
        if (!clear(p) || within(map_.chests, p, kFromChest) || within(taken, p, kFromChest) || within(map_.small_only_points, p, 50.0)) continue;
        ground.push_back(p);
    }
    Rng rng(seed);
    rng.Shuffle(free);
    rng.Shuffle(ground);
    if (near_start && start) {
        const auto nearer = [&](const Spot& a, const Spot& b) { return DistanceSq(a, *start) < DistanceSq(b, *start); };
        std::stable_sort(free.begin(), free.end(), nearer);
        std::stable_sort(ground.begin(), ground.end(), nearer);
    }
    // The next one of `from`: the first far enough from those picked, else the farthest from them.
    const auto take = [&](std::vector<Spot>& from) {
        if (from.empty()) return false;
        std::size_t best = 0;
        double bestD = -1.0;
        for (std::size_t i = 0; i < from.size() && bestD < kApart * kApart; ++i) {
            double d = kApart * kApart;
            for (const Spot& h : hourglasses_) d = std::min(d, DistanceSq(h, from[i]));
            if (d > bestD) {
                best = i;
                bestD = d;
            }
        }
        if (bestD < kFromChest * kFromChest && !hourglasses_.empty()) return false;  // never two side by side
        hourglasses_.push_back(from[best]);
        from.erase(from.begin() + static_cast<std::ptrdiff_t>(best));
        return true;
    };
    std::size_t used = 0;  // chest spots taken here
    while (hourglasses_.size() < static_cast<std::size_t>(count)) {
        if (used + 1 < open && take(free)) {
            ++used;
            continue;
        }
        if (take(ground)) continue;
        if (!take(free)) break;
        ++used;
    }
    return hourglasses_;
}

void Director::SetGroundPoints(const std::vector<std::array<double, 3>>& points, bool checking) {
    ground_checking_ = checking;
    if (points != ground_points_) ground_points_ = points;  // the adapter passes them every tick
}

void Director::ReplacePoints(std::vector<std::array<double, 3>> points) {
    if (points.empty()) return;
    map_.points = std::move(points);
    point_failures_.assign(map_.points.size(), 0);
    last_point_ = -1;
    for (auto& entry : pending_) entry.second = -1;
    for (auto& entry : ticket_point_) entry.second = -1;
}

int Director::PickPoint(const std::optional<std::array<double, 3>>& player, const PointFilter& accept, bool nearest) {
    std::vector<int> usable;
    std::vector<int> far;      // neither too close nor too far, not the last point used
    std::vector<int> inReach;  // neither too close nor too far
    std::vector<int> apart;    // not too close
    for (int i = 0; i < static_cast<int>(map_.points.size()); ++i) {
        if (point_failures_[static_cast<std::size_t>(i)] >= kMaxPointFailures) continue;
        if (accept && !accept(map_.points[static_cast<std::size_t>(i)])) continue;
        usable.push_back(i);
        const double d = player ? DistanceSq(map_.points[static_cast<std::size_t>(i)], *player) : 0.0;
        const bool tooClose = player && d < map_.min_player_distance * map_.min_player_distance;
        const bool tooFar = player && map_.max_player_distance > 0.0 && d > map_.max_player_distance * map_.max_player_distance;
        if (tooClose) continue;
        apart.push_back(i);
        if (tooFar) continue;
        inReach.push_back(i);
        if (i != last_point_) far.push_back(i);
    }
    if (usable.empty() && !map_.points.empty()) {
        if (accept) return -1;  // nothing the caller takes now; it asks again later
        // Every point failed often: forget the failures and keep trying (slowly, see SpawnFailed).
        std::fill(point_failures_.begin(), point_failures_.end(), 0);
        return PickPoint(player);
    }
    if (nearest && player && !apart.empty()) {
        return *std::min_element(apart.begin(), apart.end(), [&](int a, int b) {
            return DistanceSq(map_.points[static_cast<std::size_t>(a)], *player) < DistanceSq(map_.points[static_cast<std::size_t>(b)], *player);
        });
    }
    // A boss comes from the player's own level (the same room on the boss maps: it got stuck
    // behind a door from a point a floor away, user playtest 2026-11-03).
    if (map_.boss && player) {
        for (std::vector<int>* list : {&far, &inReach}) {
            std::vector<int> level;
            for (const int i : *list) {
                if (std::fabs(map_.points[static_cast<std::size_t>(i)][1] - (*player)[1]) <= kSameLevel) level.push_back(i);
            }
            if (!level.empty()) *list = std::move(level);
        }
    }
    const std::vector<int>& from = !far.empty() ? far : !inReach.empty() ? inReach : !apart.empty() ? apart : usable;
    if (from.empty()) return -1;
    return from[rng_.Index(from.size())];
}

std::vector<SpawnRequest> Director::Tick(double now, const std::optional<std::array<double, 3>>& player,
                                         const PointFilter& prefer) {
    std::vector<PlayerSpot> players;
    if (player) players.push_back(PlayerSpot{0, *player});
    return Tick(now, players, prefer);
}

int Director::ForSeat(int seat) const {
    return static_cast<int>(std::count_if(ticket_seat_.begin(), ticket_seat_.end(), [seat](const auto& t) { return t.second == seat; }));
}

std::size_t Director::PickSeat(const std::vector<PlayerSpot>& players) const {
    if (players.size() < 2) return 0;
    // Break ties in standing-player order after the last spawn. Always starting
    // the search at P1 alternated only P1 and P2 when the whole group cleared fast.
    const auto last = std::find_if(players.begin(), players.end(), [this](const PlayerSpot& p) { return p.seat == last_seat_; });
    const auto first = last == players.end() ? 0u : (static_cast<std::size_t>(last - players.begin()) + 1) % players.size();
    std::size_t best = first;
    int fewest = ForSeat(players[best].seat);
    for (std::size_t step = 1; step < players.size(); ++step) {
        const auto i = (first + step) % players.size();
        const int n = ForSeat(players[i].seat);
        if (n < fewest) {
            best = i;
            fewest = n;
        }
    }
    return best;
}

bool Director::SmallOnly(const std::array<double, 3>& p) const {
    constexpr double kMatchSq = 50.0 * 50.0;  // half a metre (as the map editor's points)
    return std::any_of(map_.small_only_points.begin(), map_.small_only_points.end(),
                       [&](const std::array<double, 3>& q) { return DistanceSq(p, q) <= kMatchSq; });
}

bool Director::SpecialPoint(const std::array<double, 3>& p) const {
    constexpr double kMatchSq = 50.0 * 50.0;  // half a metre (as the map editor's points)
    return std::any_of(map_.special_points.begin(), map_.special_points.end(),
                       [&](const std::array<double, 3>& q) { return DistanceSq(p, q) <= kMatchSq; });
}

bool Director::GroundPoint(const std::array<double, 3>& p) const {
    constexpr double kMatchSq = 50.0 * 50.0;  // half a metre (as the special points)
    return std::any_of(ground_points_.begin(), ground_points_.end(),
                       [&](const std::array<double, 3>& q) { return DistanceSq(p, q) <= kMatchSq; });
}

bool Director::NearAPlayer(const std::array<double, 3>& p, const std::vector<PlayerSpot>& players) const {
    const double minSq = map_.min_player_distance * map_.min_player_distance;
    return std::any_of(players.begin(), players.end(), [&](const PlayerSpot& s) { return DistanceSq(p, s.pos) < minSq; });
}

int Director::PickPointFor(const std::vector<PlayerSpot>& players, std::size_t who, const PointFilter& prefer, bool big, bool ground) {
    const std::optional<std::array<double, 3>> player =
        who < players.size() ? std::optional<std::array<double, 3>>(players[who].pos) : std::nullopt;
    // A big one while the adapter is still learning the map's ground points and knows none: no point yet (a special gives its
    // place to another, a break-in, a champion or a big add waits; the check gives up within a minute). A boss at a map point
    // alone in its arena (a champion fight's champion: nothing comes in his place) kGroundWaitAlone at most, then as before
    // the check (MrPatriot's "Coop Champion is a Coward", 2026-12-25: the Ship Deck's check never reached a point; the
    // champion stood a minute away and the online host ended the run after 30 s without an enemy). Not a special or a
    // break-in: those come only in arenas without a boss, where an empty arena between refills is no reason to give in.
    if (big && GroundOnly() && ground_points_.empty() && !(map_.boss && alive() + pending() == 0 && Elapsed() >= kGroundWaitAlone)) {
        ground_held_ = true;
        return -1;
    }
    // A big or ground-bound one with the map's special points (without them, the ground points): one of those (the
    // preferred first), else as any other. A ground point too close to a player is not taken (they are few and near the
    // players while the adapter is still learning them); the map's own marks as before.
    if ((big || ground) && HasBoundPoints()) {
        const bool own = !map_.special_points.empty();
        const PointFilter bound = [this, own, &players](const std::array<double, 3>& p) {
            return BoundPoint(p) && (own || !NearAPlayer(p, players));
        };
        int point = -1;
        if (prefer) point = PickPoint(player, [&bound, &prefer](const std::array<double, 3>& p) { return bound(p) && prefer(p); });
        if (point < 0) point = PickPoint(player, bound);
        if (point >= 0) return point;
    }
    // A big one: off the small-only points in every try but the last.
    const bool keepOff = big && !map_.small_only_points.empty();
    const auto roomy = [&](const PointFilter& f) -> PointFilter {
        if (!keepOff) return f;
        return [this, &f](const std::array<double, 3>& p) { return !SmallOnly(p) && (!f || f(p)); };
    };
    int point = -1;
    if (players.size() > 1) {
        // Not in another player's face either.
        const double minSq = map_.min_player_distance * map_.min_player_distance;
        const PointFilter apart = [&](const std::array<double, 3>& p) {
            for (std::size_t i = 0; i < players.size(); ++i) {
                if (i != who && DistanceSq(p, players[i].pos) < minSq) return false;
            }
            return true;
        };
        const PointFilter both = [&](const std::array<double, 3>& p) { return prefer(p) && apart(p); };
        if (prefer) point = PickPoint(player, roomy(both));
        if (point < 0) point = PickPoint(player, roomy(apart));
    }
    if (point < 0 && prefer) point = PickPoint(player, roomy(prefer));
    const PointFilter none;
    if (point < 0 && keepOff) point = PickPoint(player, roomy(none));
    if (point < 0) point = PickPoint(player);
    return point;
}

int Director::PickFarPoint(const std::vector<PlayerSpot>& players, const PointFilter& prefer, bool big, bool ground, int avoid) {
    if (players.empty() || map_.points.empty()) return -1;
    // How far a point is from the nearest player (squared).
    const auto nearest = [&](int i) {
        double best = 1.0e300;
        for (const PlayerSpot& s : players) best = std::min(best, DistanceSq(map_.points[static_cast<std::size_t>(i)], s.pos));
        return best;
    };
    const auto level = [&](int i) {
        return std::any_of(players.begin(), players.end(), [&](const PlayerSpot& s) {
            return std::fabs(map_.points[static_cast<std::size_t>(i)][1] - s.pos[1]) <= kSameLevel;
        });
    };
    const double maxSq = map_.max_player_distance > 0.0 ? map_.max_player_distance * map_.max_player_distance : 1.0e300;
    const bool bound = (big || ground) && HasBoundPoints();
    const bool keepOff = big && !map_.small_only_points.empty();
    // The farthest point the filter takes: a big one off the small-only points, then not the point this add failed at or
    // the last point used, then on a player's level and within reach (a boss map: from the players' room).
    const auto farthest = [&](const PointFilter& accept) {
        int best = -1, bestTier = -1;
        double bestSq = -1.0;
        for (int i = 0; i < static_cast<int>(map_.points.size()); ++i) {
            if (point_failures_[static_cast<std::size_t>(i)] >= kMaxPointFailures) continue;
            const std::array<double, 3>& p = map_.points[static_cast<std::size_t>(i)];
            if (accept && !accept(p)) continue;
            const double d = nearest(i);
            const int tier = (!keepOff || !SmallOnly(p) ? 16 : 0) + (i != avoid ? 8 : 0) + (i != last_point_ ? 4 : 0) +
                             (!map_.boss || level(i) ? 2 : 0) + (d <= maxSq ? 1 : 0);
            if (tier > bestTier || (tier == bestTier && d > bestSq)) {
                best = i;
                bestTier = tier;
                bestSq = d;
            }
        }
        return best;
    };
    int point = -1;
    if (bound && prefer) point = farthest([&](const std::array<double, 3>& p) { return BoundPoint(p) && prefer(p); });
    if (point < 0 && bound) point = farthest([&](const std::array<double, 3>& p) { return BoundPoint(p); });
    if (point < 0 && prefer) point = farthest(prefer);
    if (point < 0) point = farthest({});
    return point;
}

std::vector<SpawnRequest> Director::Tick(double now, const std::vector<PlayerSpot>& players, const PointFilter& prefer) {
    std::vector<SpawnRequest> out;
    last_now_ = now;
    if (first_tick_ < 0.0) first_tick_ = now;
    ground_held_ = false;  // PickPointFor says again
    // A boss at his story spot waits until any player comes near.
    boss_waiting_ = players.empty() ? BossWaits(now, std::nullopt)
                                    : std::all_of(players.begin(), players.end(), [&](const PlayerSpot& p) { return BossWaits(now, p.pos); });
    const bool storySpot = map_.boss && map_.boss->spawn.has_value();
    const int cap = alive_cap();
    // An enemy's call for help (CallIn): all at once, past the alive cap and the refill pause, each at a map point; the
    // budget's from then on. While one waits for a point its place is kept from the spawns below.
    for (auto it = called_queue_.begin(); it != called_queue_.end();) {
        if (now < it->at) {
            ++it;
            continue;
        }
        const MapEnemy& enemy = *it->enemy;
        const std::size_t who = PickSeat(players);
        const int point = PickPointFor(players, who, prefer, enemy.special, enemy.ground);
        if (point < 0) break;
        SpawnRequest r;
        r.ticket = next_ticket_++;
        r.unit_class = enemy.unit_class;
        r.seat = who < players.size() ? players[who].seat : -1;
        FillVariant(enemy, r);
        r.pos = map_.points[static_cast<std::size_t>(point)];
        r.called = true;
        pending_.emplace_back(r.ticket, point);
        ticket_enemy_[r.ticket] = &enemy;  // called_enemies_ lives as long as the director
        ++class_requested_[enemy.unit_class];
        if (r.seat >= 0) ticket_seat_[r.ticket] = r.seat;
        last_seat_ = r.seat;
        last_point_ = point;
        ++requested_;
        if (threat_.mod_classes.count(r.unit_class) != 0) r.mod_enemy = threat_.mod_enemy;  // ArenaThreat::mod_enemy
        out.push_back(std::move(r));
        it = called_queue_.erase(it);
    }
    const int calling = calls_waiting();
    // A guard on its own spot (ArenaThreat::guard, the Signal Flare's crate): the first spawn, past the alive cap.
    if (threat_.guard && !guard_done_ && !map_.boss && requested_ + calling < budget_ && now >= guard_retry_at_) {
        const ArenaThreat::Guard& gd = *threat_.guard;
        if (unavailable_.count(gd.enemy.unit_class) != 0) {
            guard_done_ = true;
        } else {
            SpawnRequest r;
            r.ticket = next_ticket_++;
            r.unit_class = gd.enemy.unit_class;
            FillVariant(gd.enemy, r);
            r.pos = gd.at;
            r.elite = gd.elite;
            if (!r.elite.empty()) elite_tickets_.insert(r.ticket);
            pending_.emplace_back(r.ticket, -1);  // no map point of its own
            ticket_enemy_[r.ticket] = &gd.enemy;  // threat_ lives as long as the director
            ++class_requested_[gd.enemy.unit_class];
            ++requested_;
            guard_done_ = true;
            guard_ticket_ = r.ticket;
            if (threat_.mod_classes.count(r.unit_class) != 0) r.mod_enemy = threat_.mod_enemy;  // ArenaThreat::mod_enemy
            out.push_back(std::move(r));
        }
    }
    // A big one breaking in (ArenaThreat::break_in): once its share of the budget is dead (a timed arena: of its time), the
    // next spawn, past the alive cap and the refill pause.
    const bool breakInDue = threat_.break_in && (threat_.timed_seconds > 0.0
                                                     ? Elapsed() >= threat_.break_in->at * threat_.timed_seconds
                                                     : static_cast<double>(dead_) >= threat_.break_in->at * static_cast<double>(budget_));
    if (breakInDue && !break_in_done_ && !map_.boss && requested_ + calling < budget_) {
        const ArenaThreat::BreakIn& b = *threat_.break_in;
        if (unavailable_.count(b.enemy.unit_class) != 0) {
            break_in_done_ = true;
        } else {
            const std::size_t who = PickSeat(players);
            const int point = PickPointFor(players, who, prefer, true);
            if (point >= 0) {
                SpawnRequest r;
                r.ticket = next_ticket_++;
                r.unit_class = b.enemy.unit_class;
                r.seat = who < players.size() ? players[who].seat : -1;
                FillVariant(b.enemy, r);
                r.pos = map_.points[static_cast<std::size_t>(point)];
                r.hp = b.hp;
                r.break_in = true;
                r.break_in_name = b.name;
                pending_.emplace_back(r.ticket, point);
                ticket_enemy_[r.ticket] = &b.enemy;  // threat_ lives as long as the director
                ++class_requested_[b.enemy.unit_class];
                if (r.seat >= 0) ticket_seat_[r.ticket] = r.seat;
                last_seat_ = r.seat;
                last_point_ = point;
                ++requested_;
                break_in_done_ = true;
                break_in_ticket_ = r.ticket;
                if (threat_.mod_classes.count(r.unit_class) != 0) r.mod_enemy = threat_.mod_enemy;  // ArenaThreat::mod_enemy
                out.push_back(std::move(r));
            }
        }
    }
    // The one coming with it (BreakIn::partner, the Bella Sisters): right after it, at a point of its own.
    if (break_in_done_ && !partner_done_ && threat_.break_in && threat_.break_in->partner && !map_.boss) {
        const ArenaThreat::BreakIn& b = *threat_.break_in;
        const MapEnemy& with = *b.partner;
        if (unavailable_.count(with.unit_class) != 0 || requested_ + calling >= budget_) {
            partner_done_ = true;
        } else if (now >= partner_retry_at_) {
            const std::size_t who = PickSeat(players);
            const int point = PickPointFor(players, who, prefer, true);
            if (point >= 0) {
                SpawnRequest r;
                r.ticket = next_ticket_++;
                r.unit_class = with.unit_class;
                r.seat = who < players.size() ? players[who].seat : -1;
                FillVariant(with, r);
                r.pos = map_.points[static_cast<std::size_t>(point)];
                r.hp = b.hp;
                r.break_in = true;
                r.break_in_name = b.name;
                pending_.emplace_back(r.ticket, point);
                ticket_enemy_[r.ticket] = &with;
                ++class_requested_[with.unit_class];
                if (r.seat >= 0) ticket_seat_[r.ticket] = r.seat;
                last_seat_ = r.seat;
                last_point_ = point;
                ++requested_;
                partner_done_ = true;
                partner_ticket_ = r.ticket;
                out.push_back(std::move(r));
            }
        }
    }
    // Places kept for a pair still to come (BreakIn::partner): a small budget with a full house would leave one of them out.
    // Never so many that the share of the dead they wait for could not be reached.
    int kept = 0;
    if (threat_.break_in && threat_.break_in->partner && !map_.boss) {
        kept = (break_in_done_ ? 0 : 1) + (partner_done_ ? 0 : 1);
        if (!break_in_done_) kept = std::clamp(budget_ - static_cast<int>(std::ceil(threat_.break_in->at * budget_)), 0, kept);
    }
    while (!boss_waiting_ && requested_ + kept + calling < budget_ && alive() + pending() < cap && now >= next_spawn_time_) {
        const MapEnemy* enemy = PickSpecial();
        if (enemy == nullptr) enemy = PickEnemy();
        // The player it comes for; a boss with a story spot appears there, any other unit at a map point.
        const std::size_t who = PickSeat(players);
        int point = -1;
        // A boss at a map point (a champion fight's big one) counts as big: from the map's special points (the user, 2026-12-14,
        // the Enemy issues workshop: "the big ones follow the same rule").
        if (!storySpot) point = PickPointFor(players, who, prefer, enemy != nullptr && (enemy->special || map_.boss.has_value()), enemy != nullptr && enemy->ground);
        // A ground-bound regular one (the dogs) on a map checked on foot comes only from a point it can walk from; with none
        // free another enemy comes in its place (SetGroundPoints). So does a special while none is known yet.
        if (!storySpot && enemy != nullptr && GroundOnly() &&
            ((enemy->ground && !enemy->special &&
              (point < 0 || !GroundPoint(map_.points[static_cast<std::size_t>(point)]) ||
               NearAPlayer(map_.points[static_cast<std::size_t>(point)], players))) ||
             (enemy->special && !map_.boss && point < 0))) {
            if (const MapEnemy* other = PickEnemy(true); other != nullptr) {
                enemy = other;
                point = PickPointFor(players, who, prefer, other->special, other->ground);
            }
        }
        if (enemy == nullptr || (!storySpot && point < 0)) break;
        SpawnRequest r;
        r.ticket = next_ticket_++;
        r.unit_class = enemy->unit_class;
        r.seat = who < players.size() ? players[who].seat : -1;
        FillVariant(*enemy, r);
        r.pos = storySpot ? *map_.boss->spawn : map_.points[static_cast<std::size_t>(point)];
        if (map_.boss) {
            r.boss = true;
            r.hp = static_cast<int>(std::lround(map_.boss->hp * std::max(0.1, threat_.boss_hp_mult)));
            if (storySpot) r.facing = map_.boss->facing;
        }
        // An elite: a regular enemy only, and a roll only while elites are on.
        // Mini-bosses (affixes) when the threat names them, at most elite_max_alive at once.
        const std::vector<std::string>& eliteKinds = threat_.elite_affixes.empty() ? threat_.elite_elements : threat_.elite_affixes;
        int elitesNow = 0;
        if (threat_.elite_max_alive > 0) {
            for (const auto& [id, ticket] : alive_) elitesNow += elite_tickets_.count(ticket) ? 1 : 0;
            for (const auto& [ticket, at] : pending_) elitesNow += elite_tickets_.count(ticket) ? 1 : 0;
        }
        // Ascension's bands: some specials may be elites too (ArenaThreat::elite_specials). A mod's own enemy never (a Zealot
        // among the Majini, rm/project_bingo.h).
        const bool eliteable = (!enemy->special || threat_.elite_specials.count(enemy->unit_class) != 0) && enemy->form.empty();
        if (!map_.boss && eliteable && threat_.elite_chance > 0.0 && !eliteKinds.empty() &&
            (threat_.elite_max_alive <= 0 || elitesNow < threat_.elite_max_alive) && rng_.NextDouble() < threat_.elite_chance) {
            r.elite = eliteKinds[rng_.Index(eliteKinds.size())];
            elite_tickets_.insert(r.ticket);
        }
        if (!map_.boss) RollPlagaAndVariant(*enemy, r);
        if (FromWater(*enemy, players, r)) point = -1;  // no map point of its own
        pending_.emplace_back(r.ticket, point);
        ticket_enemy_[r.ticket] = enemy;
        ++class_requested_[enemy->unit_class];
        if (r.seat >= 0) ticket_seat_[r.ticket] = r.seat;
        last_seat_ = r.seat;
        last_point_ = point;
        ++requested_;
        // A boss of that class is his fight's own numbers (Nemesis: EconomyConfig::Nemesis), the mod only his look.
        if (!r.boss && r.form.empty() && threat_.mod_classes.count(r.unit_class) != 0) r.mod_enemy = threat_.mod_enemy;  // ArenaThreat::mod_enemy
        out.push_back(std::move(r));
        // The first fill comes at once; refills are spaced out.
        if (requested_ > cap) next_spawn_time_ = now + kSpawnInterval;
    }
    // A boss's adds (AddWave): all of a wave at once, each at a map point, outside the cap.
    for (auto it = adds_queued_.begin(); it != adds_queued_.end();) {
        if (unavailable_.count(it->spec.enemy.unit_class)) {  // not loaded here: dropped
            if (it->spec.second) second_ = SecondBoss::Gone;
            it = adds_queued_.erase(it);
            continue;
        }
        if (now < it->at || (it->spec.with_boss && requested_ == 0) || (adds_held_ && !it->spec.second) || (it->spec.on_call && !second_called_)) {
            ++it;
            continue;
        }
        const std::size_t who = PickSeat(players);
        const bool big = it->spec.enemy.special || it->spec.hp > 0;
        const int farPoint = it->spec.farthest && !(big && GroundOnly() && ground_points_.empty())
                                 ? PickFarPoint(players, prefer, big, it->spec.enemy.ground, it->point) : -1;
        const int point = farPoint >= 0 ? farPoint : PickPointFor(players, who, prefer, big, it->spec.enemy.ground);
        if (point < 0) break;
        if (farPoint >= 0) last_point_ = point;  // a pack's next one from the next farthest
        const MapEnemy& enemy = it->spec.enemy;
        SpawnRequest r;
        r.ticket = next_ticket_++;
        r.unit_class = enemy.unit_class;
        r.add = true;
        r.form = enemy.form;
        r.hp_mult = enemy.hp_mult;
        r.seat = who < players.size() ? players[who].seat : -1;
        if (r.seat >= 0) ticket_seat_[r.ticket] = r.seat;
        last_seat_ = r.seat;
        r.arm = enemy.arms.empty() ? -1 : enemy.arms[rng_.Index(enemy.arms.size())];
        if (!enemy.profiles.empty()) {
            std::vector<double> weights;
            for (const EnemyProfile& p : enemy.profiles) weights.push_back(std::max(0.0, p.weight));
            const std::size_t i = rng_.WeightedIndex(weights);
            r.fields = enemy.profiles[i < enemy.profiles.size() ? i : 0].fields;
            for (const auto& [name, value] : r.fields) {
                if (name == "arm") r.arm = static_cast<std::int64_t>(value);
            }
        }
        FillMontage(enemy, r);
        r.pos = map_.points[static_cast<std::size_t>(point)];
        if (it->spec.hp > 0) r.hp = static_cast<int>(std::lround(it->spec.hp * std::max(0.1, threat_.boss_hp_mult)));
        r.elite = it->spec.elite;
        if (!r.elite.empty()) elite_tickets_.insert(r.ticket);
        r.break_in = !it->spec.banner.empty();
        r.break_in_name = it->spec.banner;
        r.called = it->spec.called;
        r.second_boss = it->spec.second;
        r.crew = it->spec.crew;
        it->point = point;
        adds_pending_[r.ticket] = std::move(*it);
        it = adds_queued_.erase(it);
        if (threat_.mod_classes.count(r.unit_class) != 0) r.mod_enemy = threat_.mod_enemy;  // ArenaThreat::mod_enemy
        out.push_back(std::move(r));
    }
    return out;
}

bool Director::ReplaceBoss(MapBoss boss) {
    if (!map_.boss || dead_ > 0 || boss.unit_class.empty() || boss.hp <= 0) return false;
    // The boss's tickets (it alone is the budget: its request pending or its unit out), forgotten as a failed spawn is.
    for (const auto& [ticket, point] : pending_) {
        ticket_seat_.erase(ticket);
        ticket_enemy_.erase(ticket);
        ticket_point_.erase(ticket);
    }
    for (const auto& [unit, ticket] : alive_) {
        ticket_seat_.erase(ticket);
        ticket_enemy_.erase(ticket);
        ticket_point_.erase(ticket);
    }
    pending_.clear();
    alive_.clear();
    class_requested_.clear();
    requested_ = 0;
    boss.spawn.reset();
    boss.facing.reset();
    boss.trigger = 0.0;
    boss.trigger_box.reset();
    boss.trigger_wait = 0.0;
    boss.phases.clear();
    map_.roster = {BossEntry(boss.unit_class, own_roster_)};
    map_.roster.front().form = boss.form;
    map_.boss = std::move(boss);
    boss_waiting_ = false;
    next_spawn_time_ = std::max(next_spawn_time_, last_now_ + kSpawnInterval);
    return true;
}

int Director::BossHp() const {
    return map_.boss ? static_cast<int>(std::lround(map_.boss->hp * std::max(0.1, threat_.boss_hp_mult))) : 0;
}

int Director::SecondBossHp() const {
    return second_ == SecondBoss::None ? 0 : static_cast<int>(std::lround(second_hp_ * std::max(0.1, threat_.boss_hp_mult)));
}

void Director::DropSecondBoss() {
    second_ = SecondBoss::None;
    std::erase_if(adds_queued_, [](const QueuedAdd& a) { return a.spec.second; });
}

bool Director::CallSecondBoss() {
    if (second_called_ || !SecondOnCall()) return false;
    second_called_ = true;
    return true;
}

bool Director::SecondOnCall() const {
    return second_ == SecondBoss::Coming && !second_called_ &&
           std::any_of(adds_queued_.begin(), adds_queued_.end(), [](const QueuedAdd& a) { return a.spec.second && a.spec.on_call; });
}

bool Director::WriteOffSecondBoss() {
    if (second_ != SecondBoss::Coming || std::erase_if(adds_queued_, [](const QueuedAdd& a) { return a.spec.second; }) == 0) return false;
    second_ = SecondBoss::Gone;
    return true;
}

int Director::CrewOut() const {
    int out = static_cast<int>(crew_alive_.size());
    for (const QueuedAdd& a : adds_queued_) out += a.spec.crew ? 1 : 0;
    for (const auto& [ticket, a] : adds_pending_) out += a.spec.crew ? 1 : 0;
    return out;
}

void Director::AddWave(std::vector<AddSpec> adds, double at) {
    for (AddSpec& a : adds) {
        if (a.second) {
            second_ = SecondBoss::Coming;
            second_hp_ = a.hp;
        }
        adds_queued_.push_back(QueuedAdd{std::move(a), at, 0});
    }
}

int Director::CallIn(const MapEnemy& enemy, int count, double at, bool grow) {
    if (map_.boss || given_up_ || count <= 0 || enemy.unit_class.empty() || unavailable_.count(enemy.unit_class) != 0) return 0;
    if (!grow) {
        const int kept = (threat_.break_in && !break_in_done_ ? 1 : 0) + (threat_.guard && !guard_done_ ? 1 : 0);
        count = std::min(count, budget_ - requested_ - static_cast<int>(called_queue_.size()) - kept);
        if (count <= 0) return 0;
    }
    called_enemies_.push_back(enemy);
    const MapEnemy* kept = &called_enemies_.back();
    for (int i = 0; i < count; ++i) called_queue_.push_back(CalledIn{kept, at});
    if (grow) budget_ += count;
    return count;
}

bool Director::BossWaits(double now, const std::optional<std::array<double, 3>>& player) const {
    if (!map_.boss || !map_.boss->spawn || requested_ > 0 || !player) return false;
    const MapBoss& b = *map_.boss;
    if (b.trigger <= 0.0 && !b.trigger_box) return false;
    if (b.trigger_wait > 0.0 && now - first_tick_ >= b.trigger_wait) return false;
    if (b.trigger_box) {
        const std::array<double, 6>& box = *b.trigger_box;
        for (int k = 0; k < 3; ++k) {
            const auto axis = static_cast<std::size_t>(k);
            if ((*player)[axis] < box[axis] || (*player)[axis] > box[axis + 3]) return true;
        }
        return false;
    }
    return DistanceSq(*b.spawn, *player) > b.trigger * b.trigger;
}

void Director::Spawned(std::uint64_t ticket, const std::string& unit_id) {
    if (const auto add = adds_pending_.find(ticket); add != adds_pending_.end()) {
        if (add->second.spec.enemy.ground && !add->second.spec.enemy.special) ground_adds_.insert(unit_id);
        if (add->second.spec.crew) crew_alive_.insert(unit_id);
        if (add->second.spec.second) {
            second_ = SecondBoss::Standing;
            second_unit_ = unit_id;
        }
        adds_pending_.erase(add);
        adds_alive_[unit_id] = ticket;
        return;
    }
    const auto it = std::find_if(pending_.begin(), pending_.end(), [ticket](const auto& p) { return p.first == ticket; });
    if (it == pending_.end()) return;
    ticket_point_[ticket] = it->second;
    pending_.erase(it);
    alive_[unit_id] = ticket;
}

std::optional<std::array<double, 3>> Director::Relocate(const std::string& unit_id,
                                                        const std::optional<std::array<double, 3>>& player,
                                                        const PointFilter& accept, bool nearest) {
    const auto it = alive_.find(unit_id);
    if (it == alive_.end()) {
        // A ground-bound add (a champion's dog) stuck outside: to a point the ground-bound come from; an add has no point of
        // its own to forget. Other adds are never moved.
        if (ground_adds_.count(unit_id) == 0 || !HasBoundPoints()) return std::nullopt;
        const int last = last_point_;
        const int to = PickPoint(player, [this, &accept](const std::array<double, 3>& p) { return BoundPoint(p) && (!accept || accept(p)); }, nearest);
        last_point_ = last;
        if (to < 0) return std::nullopt;
        ++relocations_;
        return map_.points[static_cast<std::size_t>(to)];
    }
    const auto at = ticket_point_.find(it->second);
    const int from = at != ticket_point_.end() ? at->second : -1;
    const bool known = from >= 0 && from < static_cast<int>(point_failures_.size());
    const int failures = known ? point_failures_[static_cast<std::size_t>(from)] : 0;
    if (known) point_failures_[static_cast<std::size_t>(from)] = kMaxPointFailures;  // not this arena again
    const int last = last_point_;
    last_point_ = from;
    // A big one is never moved to a small-only point.
    const auto te = ticket_enemy_.find(it->second);
    const bool big = te != ticket_enemy_.end() && te->second != nullptr && te->second->special && !map_.small_only_points.empty();
    const PointFilter roomy = [this, &accept](const std::array<double, 3>& p) { return !SmallOnly(p) && (!accept || accept(p)); };
    // A big or ground-bound one goes to one of the special points while the map has them (without them, the ground points);
    // a ground-bound regular one on a map checked on foot to none other (SetGroundPoints).
    const MapEnemy* const kind = te != ticket_enemy_.end() ? te->second : nullptr;
    const bool bound = kind != nullptr && (kind->special || kind->ground) && HasBoundPoints();
    const bool groundOnly = kind != nullptr && kind->ground && !kind->special && GroundOnly();
    const PointFilter special = [this, &accept](const std::array<double, 3>& p) { return BoundPoint(p) && (!accept || accept(p)); };
    int to = bound || groundOnly ? PickPoint(player, special, nearest) : -1;
    if (to < 0 && !groundOnly) to = PickPoint(player, big ? roomy : accept, nearest);
    if (to < 0 || to == from) {
        // Not moved: its point stays as it was.
        if (known) point_failures_[static_cast<std::size_t>(from)] = failures;
        last_point_ = last;
        return std::nullopt;
    }
    if (known && nearest) point_failures_[static_cast<std::size_t>(from)] = failures;
    ticket_point_[it->second] = to;
    ++relocations_;
    if (water_tickets_.erase(it->second) != 0) ++water_stuck_;  // stuck in the water, or since it climbed out
    return map_.points[static_cast<std::size_t>(to)];
}

bool Director::GroundBound(const std::string& unit_id) const {
    if (ground_adds_.count(unit_id) != 0) return true;
    const auto it = alive_.find(unit_id);
    if (it == alive_.end()) return false;
    const auto te = ticket_enemy_.find(it->second);
    return te != ticket_enemy_.end() && te->second != nullptr && te->second->ground && !te->second->special;
}

bool Director::InWater(const std::string& unit_id, double height) const {
    constexpr double kOverItsFloor = 60.0;
    if (!map_.water) return false;
    const auto it = alive_.find(unit_id);
    if (it == alive_.end() || water_tickets_.count(it->second) == 0) return false;
    const auto& spots = map_.water->points;
    return std::any_of(spots.begin(), spots.end(), [&](const std::array<double, 3>& p) { return height <= p[1] + kOverItsFloor; });
}

void Director::SpawnFailed(std::uint64_t ticket, bool counted) {
    ticket_seat_.erase(ticket);
    if (const auto add = adds_pending_.find(ticket); add != adds_pending_.end()) {
        // An add tries again a moment later, three times at most.
        QueuedAdd again = std::move(add->second);
        adds_pending_.erase(add);
        // A pack's one (AddSpec::farthest) counts against its point as an enemy does: the next farthest takes the retry.
        if (counted && again.spec.farthest && again.point >= 0 && again.point < static_cast<int>(point_failures_.size())) {
            ++point_failures_[static_cast<std::size_t>(again.point)];
        }
        if (!again.spec.farthest) again.point = -1;
        if (!counted || ++again.tries < 3) {
            again.at = last_now_ + 1.0;
            adds_queued_.push_back(std::move(again));
        } else if (again.spec.second) {
            second_ = SecondBoss::Gone;
        }
        return;
    }
    const auto it = std::find_if(pending_.begin(), pending_.end(), [ticket](const auto& p) { return p.first == ticket; });
    if (it == pending_.end()) return;
    if (counted && it->second >= 0 && it->second < static_cast<int>(point_failures_.size())) ++point_failures_[static_cast<std::size_t>(it->second)];
    if (water_tickets_.erase(ticket) != 0 && counted) ++water_stuck_;
    pending_.erase(it);
    Uncount(ticket);
    ticket_enemy_.erase(ticket);
    --requested_;
    // The big one breaking in tries again, three times at most; so does a guard.
    if (ticket == break_in_ticket_ && break_in_ticket_ != 0) {
        break_in_ticket_ = 0;
        if (!counted || ++break_in_tries_ < 3) break_in_done_ = false;
    }
    if (ticket == partner_ticket_ && partner_ticket_ != 0) {
        partner_ticket_ = 0;
        partner_retry_at_ = last_now_ + kSpawnInterval;
        if (!counted || ++partner_tries_ < 3) partner_done_ = false;
    }
    if (ticket == guard_ticket_ && guard_ticket_ != 0) {
        guard_ticket_ = 0;
        elite_tickets_.erase(ticket);
        if (!counted || ++guard_tries_ < 3) {
            guard_done_ = false;
            guard_retry_at_ = last_now_ + kGuardRetrySeconds;
        }
    }
    // No retry in the same frame: a refused spawn waits like a refill.
    next_spawn_time_ = std::max(next_spawn_time_, last_now_ + kSpawnInterval);
}

int Director::GiveUp() {
    const int off = std::max(0, budget_ - requested_);
    budget_ -= off;  // == requested_: nothing more is asked for
    called_queue_.clear();  // a call not asked for yet is part of `off`
    // A boss never made: its second, which waits for him, never comes either.
    if (map_.boss && requested_ == 0 && second_ == SecondBoss::Coming) {
        second_ = SecondBoss::Gone;
        std::erase_if(adds_queued_, [](const QueuedAdd& a) { return a.spec.second; });
    }
    given_up_ = true;
    return off;
}

bool Director::RetireMissing(const std::string& unit_id) {
    if (map_.boss || requested_ <= 0) return false;
    const auto it = alive_.find(unit_id);
    if (it == alive_.end()) return false;
    const auto ticket = it->second;
    ticket_seat_.erase(ticket);
    Uncount(ticket);
    ticket_enemy_.erase(ticket);
    ticket_point_.erase(ticket);
    if (water_tickets_.erase(ticket) != 0) ++water_stuck_;
    alive_.erase(it);
    --requested_;
    // Like a failed spawn, do not replace it in the same director tick.
    next_spawn_time_ = std::max(next_spawn_time_, last_now_ + kSpawnInterval);
    return true;
}

void Director::FillVariant(const MapEnemy& enemy, SpawnRequest& r) {
    r.form = enemy.form;
    r.hp_mult = enemy.hp_mult;
    // The weapon and profile: only variants within the arena's threat (all of them when none fits).
    if (!enemy.arms.empty()) {
        std::vector<std::int64_t> arms;
        for (const std::int64_t arm : enemy.arms) {
            if (Fits(threat_.table.Of(enemy, arm))) arms.push_back(arm);
        }
        if (arms.empty()) arms = enemy.arms;
        r.arm = arms[rng_.Index(arms.size())];
    } else {
        r.arm = -1;
    }
    if (!enemy.profiles.empty()) {
        std::vector<double> weights;
        bool any = false;
        for (const EnemyProfile& p : enemy.profiles) {
            const bool fits = Fits(threat_.table.Of(enemy, ProfileArm(p)));
            weights.push_back(fits ? std::max(0.0, p.weight) : 0.0);
            any = any || (fits && p.weight > 0.0);
        }
        if (!any) {
            weights.clear();
            for (const EnemyProfile& p : enemy.profiles) weights.push_back(std::max(0.0, p.weight));
        }
        const std::size_t i = rng_.WeightedIndex(weights);
        r.fields = enemy.profiles[i < enemy.profiles.size() ? i : 0].fields;
        for (const auto& [name, value] : r.fields) {
            if (name == "arm") r.arm = static_cast<std::int64_t>(value);
        }
    }
    FillMontage(enemy, r);
}

void Director::FillMontage(const MapEnemy& enemy, SpawnRequest& r) {
    if (enemy.montages.empty()) return;  // no draw: the other rosters' dice stay as they were
    for (const auto& [name, value] : r.fields) {
        if (name == "montage") return;  // the profile's own look
    }
    r.fields.emplace_back("montage", static_cast<double>(enemy.montages[rng_.Index(enemy.montages.size())]));
}

bool Director::AtClassCap(const std::string& unit_class) const {
    const int most = threat_.table.MaxPerArena(unit_class);
    if (most <= 0) return false;
    const auto it = class_requested_.find(unit_class);
    return it != class_requested_.end() && it->second >= most;
}

void Director::Uncount(std::uint64_t ticket) {
    const auto te = ticket_enemy_.find(ticket);
    if (te == ticket_enemy_.end() || te->second == nullptr) return;
    const auto it = class_requested_.find(te->second->unit_class);
    if (it != class_requested_.end() && it->second > 0) --it->second;
}

void Director::Unavailable(const std::string& unit_class) { unavailable_.insert(unit_class); }

bool Director::Died(const std::string& unit_id) {
    if (const auto add = adds_alive_.find(unit_id); add != adds_alive_.end()) {
        ticket_seat_.erase(add->second);
        adds_alive_.erase(add);
        ground_adds_.erase(unit_id);
        crew_alive_.erase(unit_id);
        if (IsSecondBoss(unit_id)) second_ = SecondBoss::Fallen;
        return true;
    }
    const auto it = alive_.find(unit_id);
    if (it == alive_.end()) return false;
    ticket_seat_.erase(it->second);
    ticket_enemy_.erase(it->second);
    ticket_point_.erase(it->second);
    water_tickets_.erase(it->second);
    alive_.erase(it);
    ++dead_;
    return true;
}

}  // namespace rm
