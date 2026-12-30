#pragma once

#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>

#include "file_redirect.h"

// The redirect's choice of file, apart from the hooks (file_redirect.cpp), so the tests reach it.
namespace rmre5::fileredirect {

/// A path as the redirect compares it: lowercase, forward slashes turned back.
inline std::wstring LowerPath(std::wstring s) {
    for (wchar_t& c : s) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
    return s;
}

/// True when `lower` lies inside the folder `root` (both LowerPath; `root` without a trailing backslash).
inline bool InsideFolder(const std::wstring& lower, const std::wstring& root) {
    return !root.empty() && lower.size() > root.size() + 1 && lower.compare(0, root.size(), root) == 0 && lower[root.size()] == L'\\';
}

/// True when the file tail `tail` (a file's, not a folder's: no trailing backslash) ends `lower` at a folder boundary
/// ("archive\x.arc" never matches "barchive\x.arc").
inline bool FileTailMatches(const std::wstring& lower, const std::wstring& tail) {
    if (tail.empty() || tail.back() == L'\\' || lower.size() < tail.size()) return false;
    if (lower.compare(lower.size() - tail.size(), tail.size(), tail) != 0) return false;
    return lower.size() == tail.size() || tail.front() == L'\\' || lower[lower.size() - tail.size() - 1] == L'\\';
}

/// Whether a redirect may answer for `lower` at all: never for a path inside `ownRoot` (the mods folder). A mod's own copy
/// of a file is read as itself, so the mod scan sees each mod's file as it is on disk and never the worn skin's file of the
/// same name (the user, 2026-11-30: "for Hunk I got Re6 chris?", "sherry once was sherry, but then I tried again and I got
/// Claire?": with HUNK's uPl00ChrisCos2.arc worn, every same-named file in the mods folder read as HUNK's, so the scan took
/// the first of them in path order, Chris RE6's, as HUNK's file).
inline bool MayRedirect(const std::wstring& lower, const std::wstring& ownRoot) { return !InsideFolder(lower, ownRoot); }

/// The file redirect (not a folder's) that answers for `lower`, or nullptr.
inline const Redirect* FileRedirectFor(const std::wstring& lower, const std::vector<Redirect>& redirects, const std::wstring& ownRoot) {
    if (!MayRedirect(lower, ownRoot)) return nullptr;
    for (const Redirect& r : redirects) {
        if (FileTailMatches(lower, r.tail)) return &r;
    }
    return nullptr;
}

// RE5 can reopen a queued finish after the lobby has changed outfits. These generated names
// have no file in the game directory. Keep their resolution independent of which models are worn.
inline void KeepQueuedFinishes(const std::vector<Redirect>& previous, std::vector<Redirect>& next) {
    for (const auto& file : previous) {
        if (!file.tail.starts_with(L"image\\archive\\rmfinish_") || !file.tail.ends_with(L".arc")) continue;
        if (std::none_of(next.begin(), next.end(), [&](const Redirect& r) { return r.tail == file.tail; }))
            next.push_back(file);
    }
}

}  // namespace rmre5::fileredirect
