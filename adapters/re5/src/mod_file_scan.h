// Files below Rogue Mercenaries\mods: downloaded archives and manually extracted files share the
// same recursive discovery path. A mod's own drop folder wins when another download has the same
// archive name.
//
// Long paths (a tester's logs of 2026-12-02 on 0.3.4c: "it extracted Leon, but then says it can't find his file"):
// Jack Krauser Reimagined unpacked in Skins\Krauser - Face Paint\ on D:\SteamLibrary puts 563 of its 603 files past
// Windows' 260 characters. The game is not long-path aware, so the standard walk failed there and stopped, and every
// folder after it (Leon, Piers, Rebecca, Sherry, Wesker, all of Weapons) was never looked at. The walk here goes
// through Windows' long form ("\\?\D:\..."), skips a folder it cannot read instead of stopping, and hands out a long
// path in that form so it opens; PlainPath gives the usual form back for comparing and showing.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "rm/common.h"

namespace rmre5::modfiles {

using FileIndex = std::map<std::string, std::vector<std::filesystem::path>>;

inline std::string LowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/// `p` without Windows' long-form prefix ("\\?\C:\x" -> "C:\x", "\\?\UNC\server\x" -> "\\server\x").
inline std::filesystem::path PlainPath(const std::filesystem::path& p) {
    const std::wstring& w = p.native();
    if (w.rfind(L"\\\\?\\UNC\\", 0) == 0) return std::filesystem::path(L"\\\\" + w.substr(8));
    if (w.rfind(L"\\\\?\\", 0) == 0) return std::filesystem::path(w.substr(4));
    return p;
}

/// `p` absolute in Windows' long form, whatever its length.
inline std::filesystem::path LongForm(const std::filesystem::path& p) {
    const std::filesystem::path plain = PlainPath(p);
    std::error_code ec;
    std::filesystem::path abs = plain.is_absolute() ? plain : std::filesystem::absolute(plain, ec);
    if (ec) abs = plain;
    std::wstring w = abs.lexically_normal().make_preferred().native();
    if (w.rfind(L"\\\\", 0) == 0) return std::filesystem::path(L"\\\\?\\UNC\\" + w.substr(2));
    return std::filesystem::path(L"\\\\?\\" + w);
}

/// `p` as it opens: as it is under 260 characters, in the long form from there on.
inline std::filesystem::path OpenablePath(const std::filesystem::path& p) {
    const std::filesystem::path plain = PlainPath(p);
    return plain.native().size() < MAX_PATH ? plain : LongForm(plain);
}

inline std::string LowerPath(const std::filesystem::path& path) {
    std::string out = LowerAscii(rm::PathText(PlainPath(path).lexically_normal()));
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
        return aPreferred != bPreferred ? aPreferred : PlainPath(a) < PlainPath(b);
    });
}

/// The download a file below the mods folder `root` belongs to, for telling mods apart: its first folder there, or under
/// Skins\ or Weapons\ (the drop folders) its first two; lower case. Empty for a file right in the mods folder or a drop folder,
/// or one outside `root`. (A tester, 2026-12-02: "RE6 Chris is now replaced by Krauser": Jack Krauser Reimagined ships a
/// Chris (S.T.A.R.S.) uPl00ChrisCos2.arc, which the deeper walk now reached and RE6 Chris took as another version of his.)
inline std::string OwnerFolder(const std::filesystem::path& root, const std::filesystem::path& file) {
    const std::filesystem::path rel = PlainPath(file).lexically_normal().lexically_relative(PlainPath(root).lexically_normal());
    std::vector<std::filesystem::path> parts(rel.begin(), rel.end());
    if (parts.size() < 2 || parts.front() == "..") return {};
    std::filesystem::path owner = parts[0];
    const std::string first = LowerAscii(rm::PathText(parts[0]));
    if (first == "skins" || first == "weapons") {
        if (parts.size() < 3) return {};
        owner /= parts[1];
    }
    return LowerPath(owner);
}

/// The one of `candidates` (files below the mods folder `root`) in `file`'s own download (OwnerFolder) with the most folders in
/// common with it, for a mod's file that sits beside another of its own (a gun pack's item picture sheet, ShopResource.arc,
/// beside its gun archive). Never another download's (2026-12-27, the user: "Chicago typewritter doesn't have the correct
/// icon, I still see the AK-47 one": Rogue Launcher hands out a pack's gun archives only, in Weapons\<its drop folder>, and
/// the nearest sheet below Weapons\ was another pack's, whose cut there is the game's own picture). Empty when none is, or
/// `file` belongs to no download.
inline std::filesystem::path NearestInSameDownload(const std::filesystem::path& root, const std::vector<std::filesystem::path>& candidates,
                                                   const std::filesystem::path& file) {
    const std::string owner = OwnerFolder(root, file);
    if (owner.empty()) return {};
    const auto folders = [](const std::filesystem::path& p) {
        std::vector<std::string> out;
        const std::string s = LowerPath(PlainPath(p).parent_path());
        std::size_t start = 0;
        for (std::size_t i = 0; i <= s.size(); ++i) {
            if (i < s.size() && s[i] != '\\') continue;
            if (i > start) out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
        return out;
    };
    const std::vector<std::string> mine = folders(file);
    std::filesystem::path best;
    std::size_t bestCommon = 0;
    for (const std::filesystem::path& c : candidates) {
        if (OwnerFolder(root, c) != owner) continue;
        const std::vector<std::string> theirs = folders(c);
        std::size_t common = 0;
        while (common < mine.size() && common < theirs.size() && mine[common] == theirs[common]) ++common;
        if (best.empty() || common > bestCommon) {
            best = c;
            bestCommon = common;
        }
    }
    return best;
}

inline bool IsArcFile(const std::filesystem::path& path) {
    std::ifstream in(OpenablePath(path), std::ios::binary);
    char magic[4] = {};
    in.read(magic, 4);
    return in.gcount() == 4 && magic[0] == 'A' && magic[1] == 'R' && magic[2] == 'C' && magic[3] == '\0';
}

/// What a walk saw: the folders it could not read (none, mostly) and the first of them.
struct WalkReport {
    int unreadable = 0;
    std::filesystem::path first;
};

/// Every file and folder below `root`, through Windows' long form so paths past 260 characters are seen. `onFile(path,
/// depth)` for each file, `onFolder(path, depth)` for each folder (return false to leave it unvisited); `depth` 0 for
/// what sits in `root`. Folders named ".rm-unpack-*" (an unpacking under way) and links (junctions, symbolic links) are
/// left out; `maxDepth` limits the folders entered (-1: all). A folder that cannot be read is counted and skipped: the
/// walk goes on. Paths are handed out as OpenablePath gives them, in name order within a folder.
template <class OnFile, class OnFolder>
WalkReport WalkTree(const std::filesystem::path& root, int maxDepth, OnFile onFile, OnFolder onFolder) {
    WalkReport report;
    std::vector<std::pair<std::filesystem::path, int>> stack{{PlainPath(root), 0}};
    while (!stack.empty()) {
        auto [dir, depth] = stack.back();
        stack.pop_back();
        const std::wstring pattern = LongForm(dir).native() + L"\\*";
        WIN32_FIND_DATAW data;
        HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
        if (find == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND) {
                if (report.unreadable++ == 0) report.first = dir;
            }
            continue;
        }
        std::vector<std::pair<std::wstring, DWORD>> entries;
        do {
            const std::wstring name = data.cFileName;
            if (name == L"." || name == L"..") continue;
            entries.emplace_back(name, data.dwFileAttributes);
        } while (FindNextFileW(find, &data));
        FindClose(find);
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return _wcsicmp(a.first.c_str(), b.first.c_str()) < 0; });
        std::vector<std::filesystem::path> folders;
        for (const auto& [name, attributes] : entries) {
            if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) continue;
            const std::filesystem::path full = dir / name;
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if (name.rfind(L".rm-unpack-", 0) == 0) continue;
                if (!onFolder(OpenablePath(full), depth)) continue;
                if (maxDepth < 0 || depth < maxDepth) folders.push_back(full);
            } else {
                onFile(OpenablePath(full), depth);
            }
        }
        // Depth first, in name order: the last pushed is walked first.
        for (auto it = folders.rbegin(); it != folders.rend(); ++it) stack.emplace_back(*it, depth + 1);
    }
    return report;
}

template <class OnFile>
WalkReport WalkFiles(const std::filesystem::path& root, int maxDepth, OnFile onFile) {
    return WalkTree(root, maxDepth, onFile, [](const std::filesystem::path&, int) { return true; });
}

inline FileIndex IndexFiles(const std::filesystem::path& root, WalkReport* report = nullptr) {
    FileIndex byName;
    std::error_code ec;
    if (!std::filesystem::is_directory(OpenablePath(root), ec)) return byName;
    const WalkReport walked = WalkFiles(root, -1, [&](const std::filesystem::path& file, int) {
        byName[LowerAscii(rm::PathText(file.filename()))].push_back(file);
    });
    if (report) *report = walked;
    for (auto& [name, paths] : byName) {
        (void)name;
        std::sort(paths.begin(), paths.end(), [](const auto& a, const auto& b) { return PlainPath(a) < PlainPath(b); });
    }
    return byName;
}

}  // namespace rmre5::modfiles
