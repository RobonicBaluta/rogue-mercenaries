#pragma once

// The pictures achievements' looks wear (rm/achievement_looks.h; the Achievement Looks workshop, 2026-12-12): a banner
// behind a name and an emblem before it, each a picture of the player's own game read at run time (nothing of Capcom's
// ships): a part of a texture in one of its archives (configs/achievements.json's `pictures`), a costume slot's bust
// ("slot:<n>"), a character's bust as ACHIEVEMENTS shows it ("bust:<character>", a mod character's own picture too) or a
// game item's picture ("item:0x<id>"). The game's thread says what each name is; the render thread draws them.

#include <map>
#include <string>

#include "rm/achievements.h"

struct IDirect3DDevice9;

namespace rmre5::lookpictures {

struct Picture {
    unsigned long long texture = 0;  // ImGui texture id; 0 = none
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    float aspect = 1.0f;             // the part's width over its height
    float focus = 0.5f;              // where a wide strip of it is cut (0 top .. 1 bottom)
};

/// Any thread: the named pictures (configs/achievements.json's) and each character's bust slot (portraits::Get's slot,
/// a mod character's picture slot too).
void SetTable(const rm::StringMap<rm::achievements::Picture>& table);
void SetBusts(std::map<std::string, int> slots);

/// Render thread, in the overlay's frame: the picture `spec` names; false when it cannot be had (the look then draws its
/// colours or its icon).
bool Get(IDirect3DDevice9* device, const std::string& spec, Picture& out);

/// The part of `p` that covers a box `aspect` wide to 1 high (cut across its middle, or at its focus down a tall one).
Picture Cover(const Picture& p, float aspect);

}  // namespace rmre5::lookpictures
