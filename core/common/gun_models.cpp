#include "rm/gun_models.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "rm/effects.h"
#include "rm/inflate.h"

namespace rm::gunmodel {
namespace {

constexpr std::size_t kArcEntry = 80;
constexpr std::size_t kArcPath = 64;
constexpr std::uint32_t kArcSizeMask = 0x00FFFFFF;
// rModel: "MOD\0", version 0x9C; the texture count at +0x20, the textures' table at +0x34, 64 bytes a path.
constexpr std::size_t kModelTextureCount = 0x20;
constexpr std::size_t kModelTextureTable = 0x34;
constexpr std::size_t kModelPath = 64;
constexpr std::uint32_t kMaxTextures = 64;
constexpr const char* kFolderRoot = "pawn\\wp\\rm\\";

std::uint32_t U16(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0] | (p[1] << 8)); }
std::uint32_t U32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

std::string Lower(std::string_view text) {
    std::string out(text);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::string_view Leaf(std::string_view path) {
    const std::size_t at = path.find_last_of("\\/");
    return at == std::string_view::npos ? path : path.substr(at + 1);
}

struct Entry {
    std::string path;
    std::uint32_t type = 0;
    std::size_t packed = 0, size = 0, at = 0;
};

// The archive's table; empty when it is no archive (or its table runs past its end).
std::vector<Entry> Table(const Bytes& archive) {
    std::vector<Entry> out;
    if (archive.size() < 8 || std::memcmp(archive.data(), "ARC\0", 4) != 0) return out;
    const std::size_t count = U16(archive.data() + 6);
    if (8 + count * kArcEntry > archive.size()) return out;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* e = archive.data() + 8 + i * kArcEntry;
        const auto* name = reinterpret_cast<const char*>(e);
        Entry entry;
        entry.path.assign(name, strnlen(name, kArcPath));
        entry.type = U32(e + kArcPath);
        entry.packed = U32(e + kArcPath + 4);
        entry.size = U32(e + kArcPath + 8) & kArcSizeMask;
        entry.at = U32(e + kArcPath + 12);
        out.push_back(std::move(entry));
    }
    return out;
}

std::optional<Bytes> Data(const Bytes& archive, const Entry& e) {
    if (e.at > archive.size() || e.packed > archive.size() - e.at) return std::nullopt;
    Bytes out;
    if (!ZlibInflate(archive.data() + e.at, e.packed, out, e.size + 1) || out.size() != e.size) return std::nullopt;
    return out;
}

const Entry* Find(const std::vector<Entry>& table, std::string_view path, std::uint32_t type) {
    const std::string want = Lower(path);
    for (const Entry& e : table) {
        if (e.type == type && Lower(e.path) == want) return &e;
    }
    return nullptr;
}

bool IsModel(const Bytes& model) {
    if (model.size() < kModelTextureTable + 4 || std::memcmp(model.data(), "MOD\0", 4) != 0) return false;
    const std::uint32_t count = U32(model.data() + kModelTextureCount);
    const std::uint32_t table = U32(model.data() + kModelTextureTable);
    return count <= kMaxTextures && table >= kModelTextureTable + 4 && table <= model.size() && count * kModelPath <= model.size() - table;
}

}  // namespace

std::string BaseModelPath(std::string_view archive_name) {
    const std::string name = Lower(archive_name);
    // "uwpNN.arc": two hex digits.
    if (name.size() != 9 || name.compare(0, 3, "uwp") != 0 || name.compare(5, 4, ".arc") != 0) return {};
    const std::string nn = name.substr(3, 2);
    if (!std::isxdigit(static_cast<unsigned char>(nn[0])) || !std::isxdigit(static_cast<unsigned char>(nn[1]))) return {};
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
                                                std::vector<std::string>* log) {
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
