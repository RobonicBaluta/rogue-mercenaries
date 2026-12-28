#include "rm/gun_models.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "arc_entries.h"
#include "rm/effects.h"

namespace rm::gunmodel {
namespace {

using arc::Data;
using arc::Entry;
using arc::Find;
using arc::IsModel;
using arc::Leaf;
using arc::Lower;
using arc::Table;
using arc::U32;
constexpr std::size_t kArcPath = arc::kPathSize;
constexpr std::size_t kModelTextureCount = arc::kModelTextureCount;
constexpr std::size_t kModelTextureTable = arc::kModelTextureTable;
constexpr std::size_t kModelPath = arc::kPathSize;
constexpr const char* kFolderRoot = "pawn\\wp\\rm\\";

}  // namespace

std::string BaseModelPath(std::string_view archive_name) {
    const std::string name = Lower(archive_name);
    // "uwpNN.arc": two hex digits.
    if (name.size() != 9 || name.compare(0, 3, "uwp") != 0 || name.compare(5, 4, ".arc") != 0) return {};
    const std::string nn = name.substr(3, 2);
    if (!std::isxdigit(static_cast<unsigned char>(nn[0])) || !std::isxdigit(static_cast<unsigned char>(nn[1]))) return {};
    // The grenade launcher is one gun (uWp0c) with an item per round (0x0125..0x0127, 0x0139..0x013B): each round's archive
    // holds the launcher's own files, its model at pawn\wp\wp0c\model\wp0c00 (the game's uWp25/26/27/39/3A/3B.arc, and the
    // Super Weapon Pack's uWp25.arc the Thunderclap's look comes from; the unit maker 0x00C4C9B0 makes a uWp0c for each).
    if (nn == "0c" || nn == "25" || nn == "26" || nn == "27" || nn == "39" || nn == "3a" || nn == "3b") return "pawn\\wp\\wp0c\\model\\wp0c00";
    return "pawn\\wp\\wp" + nn + "\\model\\wp" + nn + "00";
}

std::string BesideArchiveName(std::string_view named_id) { return "rmBeside_" + std::string(named_id); }

std::string BesideFolder(std::string_view named_id) {
    // Long ids by a hash (FNV-1a), so a texture's name still fits its 64-byte field.
    if (named_id.size() <= 16 && !named_id.empty()) return kFolderRoot + std::string(named_id);
    std::uint32_t h = 2166136261u;
    for (const char ch : named_id) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 16777619u;
    }
    char code[16];
    std::snprintf(code, sizeof(code), "u%08x", static_cast<unsigned>(h));
    return kFolderRoot + std::string(code);
}

std::string BesideModelPath(std::string_view named_id, std::string_view base_model_path) {
    return BesideFolder(named_id) + "\\" + std::string(Leaf(base_model_path));
}

std::vector<std::string> ModelTextures(const Bytes& model) {
    std::vector<std::string> out;
    if (!IsModel(model)) return out;
    const std::uint32_t count = U32(model.data() + kModelTextureCount);
    const std::uint32_t table = U32(model.data() + kModelTextureTable);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto* name = reinterpret_cast<const char*>(model.data() + table + i * kModelPath);
        out.emplace_back(name, strnlen(name, kModelPath));
    }
    return out;
}

std::optional<BesideArchive> BuildBesideArchive(const Bytes& mod_archive, std::string_view base_model_path, std::string_view named_id,
                                                std::vector<std::string>* log, const TextureEdit& edit) {
    const auto say = [log](std::string line) {
        if (log != nullptr) log->push_back(std::move(line));
    };
    const std::vector<Entry> table = Table(mod_archive);
    if (table.empty()) {
        say("the mod's file is no archive this reads");
        return std::nullopt;
    }
    const Entry* modelEntry = Find(table, base_model_path, kTypeModel);
    if (modelEntry == nullptr) {
        say("no model at " + std::string(base_model_path) + " in the mod's archive");
        return std::nullopt;
    }
    std::optional<Bytes> model = Data(mod_archive, *modelEntry);
    if (!model || !IsModel(*model)) {
        say("the model at " + modelEntry->path + " could not be read");
        return std::nullopt;
    }
    BesideArchive out;
    out.model_path = BesideModelPath(named_id, base_model_path);
    if (out.model_path.size() >= kArcPath) {
        say("the model's new path is too long: " + out.model_path);
        return std::nullopt;
    }
    const std::string folder = BesideFolder(named_id);
    std::vector<fx::ArcEntry> entries;
    std::vector<std::string> renamed;  // lower-case new paths already in the archive (a texture named twice goes in once)
    const std::uint32_t count = U32(model->data() + kModelTextureCount);
    const std::uint32_t tableAt = U32(model->data() + kModelTextureTable);
    for (std::uint32_t i = 0; i < count; ++i) {
        char* field = reinterpret_cast<char*>(model->data() + tableAt + i * kModelPath);
        const std::string path(field, strnlen(field, kModelPath));
        const Entry* tex = Find(table, path, kTypeTexture);
        if (tex == nullptr) {
            ++out.textures_kept;  // another archive's (the base gun's, a shared one): as it is
            continue;
        }
        const std::string to = folder + "\\" + std::string(Leaf(path));
        if (to.size() >= kModelPath) {
            say("a texture's new path is too long: " + to);
            return std::nullopt;
        }
        std::memset(field, 0, kModelPath);
        std::memcpy(field, to.data(), to.size());
        ++out.textures_renamed;
        if (std::find(renamed.begin(), renamed.end(), Lower(to)) != renamed.end()) continue;
        std::optional<Bytes> data = Data(mod_archive, *tex);
        if (!data) {
            say("the texture " + tex->path + " could not be read");
            return std::nullopt;
        }
        renamed.push_back(Lower(to));
        if (edit) {
            if (std::string said = edit(tex->path, *data); !said.empty()) say(std::move(said));
        }
        entries.push_back(fx::ArcEntry{to, kTypeTexture, std::move(*data)});
    }
    entries.push_back(fx::ArcEntry{out.model_path, kTypeModel, std::move(*model)});
    out.archive = fx::WriteArchive(entries);
    if (out.archive.empty()) {
        say("the archive could not be written (an entry too large)");
        return std::nullopt;
    }
    say(modelEntry->path + " -> " + out.model_path + ", " + std::to_string(out.textures_renamed) + " of its textures with it" +
        (out.textures_kept > 0 ? ", " + std::to_string(out.textures_kept) + " kept as named" : std::string()));
    return out;
}

}  // namespace rm::gunmodel
