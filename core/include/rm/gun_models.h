#pragma once

// A unique's own model beside its base gun (research/beside.md; the user, 2026-12-01: "it should be its own gun"): the base gun
// keeps the game's own model, and the unique's record wears its mod's model, loaded under a path of its own. A weapon mod
// replaces its base gun's whole archive (uWp02.arc for the M92F): its model sits at the base gun's model path
// ("pawn\wp\wp02\model\wp0200") and names its textures in 64-byte fields (rModel, "MOD\0" version 0x9C: the count at +0x20,
// the table's offset at +0x34). The archive built here holds a copy of that model and of the textures it names that the mod's
// archive holds, each renamed under "pawn\wp\rm\<code>\", the model's fields to match; it loads beside the game's own archive
// without a clash (a mod's textures often keep the game's names: the M1911 Silenced's wp1100_BM).

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rm::gunmodel {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint32_t kTypeModel = 0x58A15856;    // rModel (.mod), as the archives name it
inline constexpr std::uint32_t kTypeTexture = 0x241F5DEB;  // rTexture (.tex)
/// Raised when what BuildBesideArchive makes changes (an archive built before is built again).
inline constexpr int kBuilderVersion = 1;

/// The base gun's model path in its archive, "pawn\wp\wpNN\model\wpNN00" for "uWpNN.arc" (any case: "uWp1E.arc" gives wp1e);
/// empty for any other name.
std::string BaseModelPath(std::string_view archive_name);

/// The name the game loads a unique's archive by ("Image\Archive\<name>"): "rmBeside_<named id>".
std::string BesideArchiveName(std::string_view named_id);

/// The folder of a unique's renamed files: "pawn\wp\rm\<named id>", or "pawn\wp\rm\u<8 hex>" (a hash of the id) when the
/// id is long.
std::string BesideFolder(std::string_view named_id);

/// The path the unique's model is loaded at: BesideFolder's, with the base model path's last part ("wp0200").
std::string BesideModelPath(std::string_view named_id, std::string_view base_model_path);

struct BesideArchive {
    Bytes archive;           // rm::fx::WriteArchive's: the textures renamed, then the model
    std::string model_path;  // BesideModelPath
    int textures_renamed = 0;  // the model's textures the mod's archive holds, renamed with it
    int textures_kept = 0;     // the others, left as they are (another archive's, the base gun's)
};

/// A texture's bytes changed as they are copied (a season finish paints the gun's: rm/gun_finish.h), by its path in the
/// source archive; a line for the log when it says something ("" nothing).
using TextureEdit = std::function<std::string(std::string_view path, Bytes& texture)>;

/// The unique's archive from its weapon mod's archive (its bytes): the model at `base_model_path` (any case), its textures
/// that the archive holds (any case) renamed under BesideFolder(named_id), each through `edit` when given. One line per step
/// in `log`; nullopt when the archive holds no such model, it is no model this reads, or a renamed path would not fit its
/// 64-byte field.
std::optional<BesideArchive> BuildBesideArchive(const Bytes& mod_archive, std::string_view base_model_path, std::string_view named_id,
                                                std::vector<std::string>* log, const TextureEdit& edit = {});

/// The texture paths a model names (its 64-byte fields, in order); empty when it is no model this reads.
std::vector<std::string> ModelTextures(const Bytes& model);

}  // namespace rm::gunmodel
