// The style mode's rules (rm/style.h).

#include "rm/style.h"

#include <algorithm>
#include <cmath>

namespace rm::style {

double GaugeMax(const Rules& r) { return std::max(0.0, r.step) * static_cast<double>(kLetters.size()); }

int LetterOf(const Rules& r, double gauge) {
    if (!(r.step > 0.0) || !(gauge > 0.0)) return 0;
    return std::clamp(static_cast<int>(std::floor(gauge / r.step)), 0, static_cast<int>(kLetters.size()) - 1);
}

double FillOf(const Rules& r, double gauge) {
    if (!(r.step > 0.0)) return 0.0;
    const int letter = LetterOf(r, gauge);
    return std::clamp((gauge - letter * r.step) / r.step, 0.0, 1.0);
}

double Drained(const Rules& r, double gauge, double seconds) {
    double g = std::clamp(gauge, 0.0, GaugeMax(r));
    double t = std::max(0.0, seconds);
    for (int guard = 0; guard < 16 && t > 0.0 && g > 0.0; ++guard) {
        int letter = LetterOf(r, g);
        double bottom = letter * r.step;
        if (g <= bottom && letter > 0) {  // on a letter's edge: the one below drains
            --letter;
            bottom -= r.step;
        }
        const double rate = r.drain[static_cast<std::size_t>(letter)];
        if (!(rate > 0.0)) break;
        const double need = (g - bottom) / rate;
        if (t < need) {
            g -= t * rate;
            break;
        }
        g = bottom;
        t -= need;
    }
    return std::max(0.0, g);
}

double KillGain(const Rules& r, std::string_view kind, bool melee, bool big, const std::vector<std::string>& recent) {
    double gain = r.kill_gain;
    if (melee) gain *= r.melee_gain;
    if (big) gain *= r.big_gain;
    if (std::find(recent.begin(), recent.end(), kind) != recent.end()) gain *= r.repeat_gain;
    return std::max(0.0, gain);
}

void Remember(const Rules& r, std::vector<std::string>& recent, std::string kind) {
    recent.push_back(std::move(kind));
    const auto keep = static_cast<std::size_t>(std::max(0, r.variety));
    if (recent.size() > keep) recent.erase(recent.begin(), recent.end() - static_cast<std::ptrdiff_t>(keep));
}

double Hit(const Rules& r, double gauge) { return std::max(0.0, gauge - std::max(0, r.hit_letters) * r.step); }

std::int64_t Par(const Rules& r, double seconds, int threat_level) {
    const double levels = static_cast<double>(std::max(0, threat_level - 1));
    return static_cast<std::int64_t>(std::lround(std::max(0.0, r.par_per_second * seconds * (1.0 + r.par_per_level * levels))));
}

Grade GradeOf(const Rules& r, std::int64_t points, std::int64_t par) {
    Grade g;
    g.par = std::max<std::int64_t>(0, par);
    if (g.par <= 0) return g;
    const auto mark = [&](std::size_t i) { return static_cast<std::int64_t>(std::lround(static_cast<double>(g.par) * r.marks[i])); };
    for (std::size_t i = 0; i < r.marks.size(); ++i) {
        if (points >= mark(i)) g.passed = static_cast<int>(i) + 1;
    }
    if (g.passed < static_cast<int>(r.marks.size())) g.next = mark(static_cast<std::size_t>(g.passed));
    return g;
}

std::optional<Rating> RatingOf(int passed) {
    switch (passed) {
        case 1: return Rating::C;
        case 2: return Rating::B;
        case 3: return Rating::A;
        case 4:
        case 5: return Rating::S;
        default: return std::nullopt;
    }
}

Draw DrawBoxes(const Rules& r, int passed, Rng& rng) {
    Draw d;
    if (passed >= 5) {
        const int most = std::max(r.splus_min, r.splus_max);
        const int count = r.splus_min + static_cast<int>(rng.Index(static_cast<std::size_t>(most - r.splus_min + 1)));
        d.tiers.assign(static_cast<std::size_t>(std::max(1, count)), kTiers - 1);
        return d;
    }
    const auto& counts = r.wheel[static_cast<std::size_t>(std::clamp(passed, 0, 4))];
    for (int tier = 0; tier < kTiers; ++tier) {
        for (int i = 0; i < counts[static_cast<std::size_t>(tier)]; ++i) d.wheel.push_back(tier);
    }
    if (d.wheel.empty()) d.wheel.push_back(0);  // the loader refuses an empty wheel; never a run without a box
    rng.Shuffle(d.wheel);
    const std::size_t stop = rng.Index(d.wheel.size());
    d.stops.push_back(static_cast<int>(stop));
    d.tiers.push_back(d.wheel[stop]);
    return d;
}

}  // namespace rm::style
