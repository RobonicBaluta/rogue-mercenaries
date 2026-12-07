#pragma once

// Reading the game's archives (.arc, "ARC\0" version 7: a count, 80-byte entries (path, type, packed size, size in the low 24
// bits, offset), each entry's data a zlib stream) and its models' texture tables (rModel, "MOD\0" version 0x19C: the texture
// count at +0x20, the table's offset at +0x34, 64 bytes a path). Internal to the core: the unique's archive beside its base
// gun (gun_models.cpp) and a player's own look beside another in the same costume slot (costume_looks.cpp) read archives so.

#include <cctype>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/inflate.h"

namespace rm::arc {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::size_t kEntrySize = 80;
inline constexpr std::size_t kPathSize = 64;
inline constexpr std::uint32_t kSizeMask = 0x00FFFFFF;
inline constexpr std::size_t kModelTextureCount = 0x20;
inline constexpr std::size_t kModelTextureTable = 0x34;
inline constexpr std::uint32_t kMaxModelTextures = 64;

inline std::uint32_t U16(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0] | (p[1] << 8)); }
inline std::uint32_t U32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

inline std::string Lower(std::string_view text) {
    std::string out(text);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

inline std::string_view Leaf(std::string_view path) {
    const std::size_t at = path.find_last_of("\\/");
    return at == std::string_view::npos ? path : path.substr(at + 1);
}

struct Entry {
    std::string path;
    std::uint32_t type = 0;
    std::size_t packed = 0, size = 0, at = 0;
};

/// The archive's table; empty when it is no archive (or its table runs past the bytes given: a head of the file is enough).
inline std::vector<Entry> Table(const Bytes& archive) {
    std::vector<Entry> out;
    if (archive.size() < 8 || std::memcmp(archive.data(), "ARC\0", 4) != 0) return out;
    const std::size_t count = U16(archive.data() + 6);
    if (8 + count * kEntrySize > archive.size()) return out;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t* e = archive.data() + 8 + i * kEntrySize;
        const auto* name = reinterpret_cast<const char*>(e);
        Entry entry;
        entry.path.assign(name, strnlen(name, kPathSize));
        entry.type = U32(e + kPathSize);
        entry.packed = U32(e + kPathSize + 4);
        entry.size = U32(e + kPathSize + 8) & kSizeMask;
        entry.at = U32(e + kPathSize + 12);
        out.push_back(std::move(entry));
    }
    return out;
}

/// The bytes the head of an archive needs for its whole table (8 + 80 a count); 0 when the first 8 are no archive's.
inline std::size_t TableBytes(const std::uint8_t* first8) {
    if (std::memcmp(first8, "ARC\0", 4) != 0) return 0;
    return 8 + U16(first8 + 6) * kEntrySize;
}

/// An entry's data, inflated; nullopt when it runs past the archive or does not inflate to its size.
inline std::optional<Bytes> Data(const Bytes& archive, const Entry& e) {
    if (e.at > archive.size() || e.packed > archive.size() - e.at) return std::nullopt;
    Bytes out;
    if (!ZlibInflate(archive.data() + e.at, e.packed, out, e.size + 1) || out.size() != e.size) return std::nullopt;
    return out;
}

/// The entry of `type` at `path` (any case); null when none.
inline const Entry* Find(const std::vector<Entry>& table, std::string_view path, std::uint32_t type) {
    const std::string want = Lower(path);
    for (const Entry& e : table) {
        if (e.type == type && Lower(e.path) == want) return &e;
    }
    return nullptr;
}

/// True when `model` is a model whose texture table this reads.
inline bool IsModel(const Bytes& model) {
    if (model.size() < kModelTextureTable + 4 || std::memcmp(model.data(), "MOD\0", 4) != 0) return false;
    const std::uint32_t count = U32(model.data() + kModelTextureCount);
    const std::uint32_t table = U32(model.data() + kModelTextureTable);
    return count <= kMaxModelTextures && table >= kModelTextureTable + 4 && table <= model.size() && count * kPathSize <= model.size() - table;
}

}  // namespace rm::arc
