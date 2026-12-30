#pragma once

// A season gun finish on the player's own gun (desk card seasonal-shop; the user's answers on the Season Shop Rework
// workshop, 2026-12-11, https://claude.ai/artifact/J4p9zLjrKtm5DHpriR4p6h: "gun finishes", "one gun, one finish", "finishes
// ship once the partner sees them online"). The mod ships nothing of the game: a finish is made on the player's PC from
// their own copy of the gun's archive (uWp02.arc for the M92F), a copy of its model and textures under a folder of their
// own (rm/gun_models.h, as a unique beside its base gun), its colour maps (_BM) painted and its specular maps (_MM) made
// shinier or duller. The game's own gun stays as it is: every player wears their own.
//
// The paint is the workshop's renders' (build/workshops/seasonal-shop/work/finish_nodes.py, the Blender nodes the user saw):
// each texel's brightness (its luminance, gamma 1/2.2, stretched between the texture's 5th and 95th percentiles) is the
// gun's own detail, 0 to 1. A solid finish (gold, chrome, night ops) is its ramp at that detail; a pattern (arctic camo,
// the Uroboros veins) is its ramp at the pattern's value where the texel lies in the texture (its UV, as the renders laid
// it), darker or lighter by the detail (0.35 + 0.85 x detail). Camo steps between its colours; veins blend.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/dxt.h"
#include "rm/gun_models.h"

namespace rm::gunfinish {

using Bytes = std::vector<std::uint8_t>;

/// Raised when what a finish's archive holds changes (an archive built before is built again).
inline constexpr int kFinishVersion = 1;

// Worn and Stripes came with the Credits crate (desk card shop; the user's answers on the Credits Shop and Crate workshop,
// 2026-12-27, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh: Battle-worn and Kijuju Heat): worn lays one colour over the
// gun's own texture where its noise is high (the paint rubbed through in the rest), stripes are diagonal bands stepping
// between the ramp's colours.
enum class Pattern { Solid, Camo, Veins, Worn, Stripes };
std::optional<Pattern> PatternOf(std::string_view name);  // the configs' words: "solid", "camo", "veins", "worn", "stripes"

struct Stop {
    float at = 0.0f;               // 0..1, ascending
    std::uint32_t rgb = 0;         // 0xRRGGBB (sRGB, as season.json writes it)
};

// Workshop print in normalized weapon space. A drop carries one shared layer, never a copy per tile/frame.
struct Design {
    const char* id;
    const char* gun;
    float x, y, scale;
    // 102 px item picture. The gun points up and left. Origin, muzzle vector, and up vector in pixels.
    float cx, cy, dx, dy, ux, uy;
    bool fixed = false;
};
const Design* DesignOf(std::string_view id);
struct Ink {
    std::vector<dxt::Rgba> pixels;
    std::uint32_t stamp = 0;
};
using Layer = std::shared_ptr<const Ink>;
Layer ReadInk(const Design& design, unsigned width, unsigned height, const Bytes& bgra);

struct Paint {
    Pattern pattern = Pattern::Solid;
    float scale = 5.0f;            // the pattern's features across the texture (camo, veins)
    std::vector<Stop> ramp;        // at least one
    float shine = 1.0f;            // the specular map's brightness, times
    std::uint32_t seed = 0;        // the pattern's (Seed(finish id)): the same finish draws the same on every PC
    // A crate's drop (rm/crates.h): how far the paint is worn off, 0 (mint) to 1 (battered): where a second noise (its own
    // seed's) is high the gun's own texture shows through. 0: none (a season finish).
    float wear = 0.0f;
    const Design* design = nullptr;
    Layer ink;
    bool Fixed() const { return design && design->fixed; }
};

/// The pattern's seed for a finish id (FNV-1a).
std::uint32_t Seed(std::string_view finish_id);

/// The ramp's colour at `t` (0..1): blended between its stops in linear light (camo and stripes: the stop at or below `t`, no
/// blend).
dxt::Rgba RampAt(const Paint& paint, float t);
/// The pattern's value at (u, v) of the texture, 0..1 (0.5 on average): smooth value noise, three octaves for camo and worn and
/// six with its own position bent by more noise for the veins; stripes a saw across diagonal bands (their angle and place
/// the seed's). Solid: 0.5.
float PatternAt(const Paint& paint, float u, float v);
/// How much of the gun's own texture shows through the paint at (u, v), 0..1 (none with no wear).
float WearAt(const Paint& paint, float u, float v);

/// A texture's detail range: the 5th and 95th percentiles of its texels' brightness (luminance of the linear colour, gamma
/// 1/2.2), the second at least 0.05 above the first.
struct Levels {
    float lo = 0.0f, hi = 1.0f;
};
/// A texel's detail in a range, 0..1.
float DetailOf(dxt::Rgba c, Levels levels);
/// A texel painted: `c`'s detail, the pattern at (u, v). Its alpha stays.
dxt::Rgba PaintTexel(const Paint& paint, dxt::Rgba c, Levels levels, float u, float v);
/// The levels of some texels (those with alpha above 12; all when none has).
Levels LevelsOf(const std::vector<dxt::Rgba>& texels);

/// What a model's texture is to a finish, by its path: _BM its colour map (painted), _MM its specular map (shine), any
/// other (a normal map) left as it is.
enum class Role { Colour, Specular, Other };
Role RoleOf(std::string_view texture_path);

/// A texture (.tex, "TEX\0" version 0x70, one image, DXT1 or DXT5, its levels one after another as its table says)
/// painted in place: a colour map's every level (the 4x4 blocks of a solid finish keep their texels' order, a pattern's are
/// encoded again from their painted texels; a DXT1 block with transparent texels keeps its kind), a specular map's colours
/// times the shine. The alpha stays. False, the bytes untouched and why in `why`, when it is no texture this reads.
bool PaintTexture(Bytes& tex, Role role, const Paint& paint, std::string* why);

/// An item picture painted (straight alpha, row by row, `width` x `height`): the SHOP's tiles show the gun in the finish.
void PaintPicture(std::vector<dxt::Rgba>& pixels, int width, int height, const Paint& paint);

/// The id of a gun model in a finish: "f" + model + finish ("fwp02gold"); its files' folder pawn\wp\rm\<id> (at most 16
/// characters, or a hash: rm::gunmodel::BesideFolder).
std::string FinishId(std::string_view model, std::string_view finish);
/// The name the game loads its archive by ("Image\Archive\<name>.arc"): "rmFinish_<id>".
std::string FinishArchiveName(std::string_view id);
/// The base gun's archive for a model folder ("wp02" -> "uWp02.arc").
std::string GameArchiveName(std::string_view model);

/// A gun in a finish: the model at `base_model_path` in the player's own copy of the gun's archive and the textures it names
/// that the archive holds, renamed under the finish's folder (rm::gunmodel::BuildBesideArchive), each colour and specular
/// map painted. One line per step in `log`; nullopt as BuildBesideArchive.
std::optional<gunmodel::BesideArchive> BuildFinishArchive(const Bytes& game_archive, std::string_view base_model_path, std::string_view id,
                                                          const Paint& paint, std::vector<std::string>* log);

}  // namespace rm::gunfinish
