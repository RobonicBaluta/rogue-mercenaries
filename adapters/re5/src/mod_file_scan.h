// Files below Rogue Mercenaries\mods: downloaded archives and manually extracted files share the
// same recursive discovery path. A mod's own drop folder wins when another download has the same
// archive name.
#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "rm/common.h"

namespace rmre5::modfiles {

using FileIndex = std::map<std::string, std::vector<std::filesystem::path>>;

inline std::string LowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string LowerPath(const std::filesystem::path& path) {
    std::string out = LowerAscii(rm::PathText(path.lexically_normal()));
    std::replace(out.begin(), out.end(), '/', '\\');
    return out;
}

inline bool IsBelowFolder(const std::filesystem::path& file, const std::filesystem::path& folder) {
    const std::string child = LowerPath(file);
    std::string parent = LowerPath(folder);
    while (!parent.empty() && parent.back() == '\\') parent.pop_back();
    return child.size() > parent.size() && child.compare(0, parent.size(), parent) == 0 && child[parent.size()] == '\\';
}

inline void PreferFolder(std::vector<std::filesystem::path>& candidates, const std::filesystem::path& folder) {
    std::stable_sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b) {
        const bool aPreferred = IsBelowFolder(a, folder);
        const bool bPreferred = IsBelowFolder(b, folder);
        return aPreferred != bPreferred ? aPreferred : a < b;
    });
}

inline bool IsArcFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    char magic[4] = {};
    in.read(magic, 4);
    return in.gcount() == 4 && magic[0] == 'A' && magic[1] == 'R' && magic[2] == 'C' && magic[3] == '\0';
}

inline FileIndex IndexFiles(const std::filesystem::path& root) {
    FileIndex byName;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) return byName;
    for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_directory(ec)) {
            const std::wstring name = it->path().filename().wstring();
            if (name.compare(0, 11, L".rm-unpack-") == 0) {
                it.disable_recursion_pending();
                continue;
            }
        }
        if (it->is_regular_file(ec)) byName[LowerAscii(rm::PathText(it->path().filename()))].push_back(it->path());
    }
    for (auto& [name, paths] : byName) {
        (void)name;
        std::sort(paths.begin(), paths.end());
    }
    return byName;
}

}  // namespace rmre5::modfiles
