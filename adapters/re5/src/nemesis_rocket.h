#pragma once

// A rocket is a point at its nose. All lengths are game centimetres. The laser
// supplies a direction only. A clear shot can pass the spot where it locked.
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace rmre5::rocket {

using Point = std::array<float, 3>;
using Bodies = std::array<std::optional<Point>, 4>;

inline constexpr char kArchive[] = "rmRockets";
inline constexpr wchar_t kFile[] = L"configs\\models\\rmRockets.arc";
inline constexpr char kTube[] = "pawn\\wp\\rm\\rockets\\model\\tube";
inline constexpr char kRound[] = "pawn\\wp\\rm\\rockets\\model\\round";
inline constexpr float kLip = 52.0f;
inline constexpr float kLength = 64.0f;
inline constexpr float kSpeed = 2500.0f;    // 15 m in 0.6 seconds
inline constexpr float kLimit = 12000.0f;  // leave the map without a blast
inline constexpr float kRadius = 32.0f;

inline Point Minus(const Point& a, const Point& b) { return {a[0]-b[0], a[1]-b[1], a[2]-b[2]}; }
inline Point Along(const Point& a, const Point& v, float d) { return {a[0]+v[0]*d, a[1]+v[1]*d, a[2]+v[2]*d}; }
inline float Dot(const Point& a, const Point& b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
inline float Length(const Point& a) { return std::sqrt(Dot(a, a)); }
inline Point Direction(const Point& a, const Point& b) {
    const auto v = Minus(b, a);
    const float d = Length(v);
    return d > 0.01f ? Along({}, v, 1.0f/d) : Point{0,0,1};
}

// Keep the lip on the near side of a player leaning into the weapon.
inline Point Muzzle(const Point& centre, const Point& target) {
    const float gap = Length(Minus(target,centre));
    return Along(centre,Direction(centre,target),std::clamp(gap - 1.0f,0.0f,kLip));
}

// Both props have a local +Z axis. Yaw then pitch keeps the sight on top
// even when shooting directly backwards or across different floors.
inline std::array<float,4> Rotation(const Point& axis) {
    const float y = 0.5f * std::atan2(axis[0],axis[2]);
    const float x = -0.5f * std::atan2(axis[1],std::hypot(axis[0],axis[2]));
    return {std::cos(y)*std::sin(x), std::sin(y)*std::cos(x), -std::sin(y)*std::sin(x), std::cos(y)*std::cos(x)};
}

// Sweep relative to the moving player, so a dropped frame cannot tunnel
// through a runner. The capsule has a vertical spine from shin to shoulder.
inline float Entry(const Point& start, const Point& end, const Point& before, const Point& after) {
    const auto a = Minus(start,before);
    const auto v = Minus(Minus(end,after),a);
    constexpr float low = kRadius, high = 143.0f;
    float first = 2.0f;  // a fraction > 1 is a miss
    const auto intersect = [&](Point offset, Point step, bool barrel) {
        const float c = Dot(offset,offset) - kRadius*kRadius;
        const float b = Dot(offset,step);
        const float s = Dot(step,step);
        const float disc = b*b - s*c;
        if (c > 0.0f && (s < 0.0001f || b >= 0.0f || disc < 0.0f)) return;
        const float t = c <= 0.0f ? 0.0f : c / (-b + std::sqrt(disc));
        const float y = a[1] + t*v[1];
        if (t <= 1.0f && (!barrel || (y >= low && y <= high))) first = std::min(first,t);
    };
    intersect({a[0],0,a[2]}, {v[0],0,v[2]}, true);
    for (float h : {low,high}) intersect({a[0],a[1]-h,a[2]}, v, false);
    return first;
}

struct Flight {
    bool active = false;
    Point start{}, axis{}, nose{};
    float distance = 0;
    Bodies previous{};

    Point Tail() const { return Along(nose,axis,-kLength); }
    Point Next(float seconds) const {
        return Along(start,axis,std::min(kLimit,distance + kSpeed*std::max(0.0f,seconds)));
    }
};

inline Flight Launch(const Point& muzzle, const Point& lock, const Bodies& players) {
    return {true,muzzle,Direction(muzzle,lock),muzzle,0,players};
}

struct Impact {
    Point at{};
    int seat = -1;  // scenery
};

// The host supplies the first solid surface on this segment. Resolve the
// nearest contact, including a different player in front of that surface.
inline std::optional<Impact> Advance(Flight& f, const Point& end, const Bodies& players, const std::optional<Point>& wall) {
    if (!f.active) return {};
    const Point step = Minus(end,f.nose);
    const float length = Length(step);
    float best = wall ? std::clamp(Dot(Minus(*wall,f.nose),f.axis) / std::max(0.001f,length),0.0f,1.0f) : 2.0f;
    int seat = -1;
    for (std::size_t i = 0; i < players.size(); ++i) {
        if (!players[i]) continue;
        const auto& p = *players[i];
        // A warp or revive does not sweep a body across the whole arena.
        const auto& prev = f.previous[i] && Length(Minus(*f.previous[i],p)) < 500.0f ? *f.previous[i] : p;
        const float at = Entry(f.nose,end,prev,p);
        if (at < best) {
            best = at;
            seat = static_cast<int>(i);
        }
    }
    f.previous = players;
    if (best <= 1.0f) {
        f.active = false;
        f.nose = Along(f.nose,step,best);
        // Keep the explosion on the shooter's side of the surface, even
        // when this tick started less than the clearance away.
        const float back = seat < 0 ? std::min(5.0f,f.distance + length*best) : 0.0f;
        return Impact{Along(f.nose,f.axis,-back),seat};
    }
    f.nose = end;
    f.distance = Length(Minus(end,f.start));
    if (f.distance >= kLimit - 0.1f) f.active = false;
    return {};
}

}  // namespace rmre5::rocket
