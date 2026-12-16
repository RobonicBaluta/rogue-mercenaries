// Where a Bonus Time hourglass stands at a map's spot (Discord "Unreachable Hourglasses" 1582715601405743207, MrPatriot,
// 2026-12-16: "they're halfway through the floor, so the pickup button never appears"). The spots are the walk mesh's, which
// runs up to 15 cm under the floor one sees, and the game leaves an item just where it is made. Its PICK UP prompt needs a
// clear line from the player to a point 5 cm over the item (re5_layout.h kFnItemMakeAt), cast against the mesh one sees: a
// hourglass further under that floor than those 5 cm can never be taken. So it stands where the Mercenaries maps' own 33 do,
// some 9 cm over the higher of the two floors. A spot with something solid over it (a ledge, a stack of pipes) or with no floor
// to walk on near it (it hangs in the air, or is on something nobody gets to) is refused.
// Pure: the casts are the caller's (world.cpp), the tests give layers of their own.
#pragma once

#include <algorithm>
#include <optional>

namespace rmre5 {

enum class StandMesh { Walked, Seen };  // the stage's two collision meshes: what characters stand on, what is seen and shot

struct StandHit {
    float y = 0.0f;
    bool water = false;  // a water surface: the prompt's lines go through it, nothing stands on it
};

struct GlassStand {
    bool fits = false;
    float y = 0.0f;                        // where it stands, when it fits
    std::optional<float> walked, seen;     // the two floors found at the spot
    std::optional<float> over;             // what stands over the spot, when that is why it does not fit; else no floor to walk on
};

inline constexpr float kGlassLift = 9.0f;          // over the floor: the Mercenaries maps' own stand 5 to 12 over theirs
inline constexpr float kGlassFloorUp = 60.0f;      // a floor this far over the spot is still the spot's
inline constexpr float kGlassFloorDown = 120.0f;
inline constexpr float kGlassBuried = 200.0f;      // nothing there: a spot under the ground (Savanna's, 93 cm), the ground this far up
inline constexpr float kGlassRoom = 170.0f;        // a person's height free over it

// What a cast down from `from` to `to` meets first, water left out. `cast(mesh, from, to)` is std::optional<StandHit>.
template <class Cast>
std::optional<float> StandFloor(const Cast& cast, StandMesh mesh, float from, float to) {
    for (int k = 0; k < 4 && from - to > 1.0f; ++k) {
        const std::optional<StandHit> hit = cast(mesh, from, to);
        if (!hit) return std::nullopt;
        if (!hit->water) return hit->y;
        from = hit->y - 1.0f;
    }
    return std::nullopt;
}

template <class Cast>
GlassStand StandGlass(float spot, const Cast& cast) {
    GlassStand s;
    float top = spot + kGlassFloorUp;
    s.walked = StandFloor(cast, StandMesh::Walked, top, spot - kGlassFloorDown);
    s.seen = StandFloor(cast, StandMesh::Seen, top, spot - kGlassFloorDown);
    if (!s.walked && !s.seen) {
        const float low = top;
        top = spot + kGlassBuried;
        s.walked = StandFloor(cast, StandMesh::Walked, top, low);
        s.seen = StandFloor(cast, StandMesh::Seen, top, low);
    }
    if (!s.walked) return s;  // the Engine Room's hangs 1.7 m up; Worship Area's is on a top 2 m over where one walks
    const float floor = std::max(*s.walked, s.seen.value_or(*s.walked));
    for (const StandMesh mesh : {StandMesh::Walked, StandMesh::Seen}) {
        if (const auto over = StandFloor(cast, mesh, floor + kGlassRoom, top)) s.over = std::max(s.over.value_or(*over), *over);
    }
    s.fits = !s.over;
    s.y = floor + kGlassLift;
    return s;
}

}  // namespace rmre5
