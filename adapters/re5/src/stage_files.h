#pragma once

#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// The stage's archive when two maps share its name (fan maps, rm/fan_maps.h: a fan map is the game's s401.arc made over, read
// from the mods folder while an arena plays on it). The game keeps an archive it already holds and is asked for again, by name
// alone: the Mines after a fan map made over the Mines kept the fan map's file, and the other way round. Here, apart from the
// hook (resources.cpp) so the tests reach it: which of the stage list's requests hold another file than the one wanted now.
namespace rmre5::stagefiles {

/// A request of the list about to be committed: "Image\Archive\s401", its state (0 not asked for this time: let go of; 1 and 4
/// new; 3 asked for again and kept).
struct Request {
    std::string path;
    int state = 0;
};

/// The file each stage archive in memory was read from, by its request's path in lowercase ("" the game's own).
using Files = std::map<std::string, std::wstring>;

/// "Image\Archive\s401" and "...\s401Sub": a stage's.
inline bool IsStageArchive(std::string_view path) {
    const std::size_t slash = path.find_last_of("\\/");
    const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    const auto digit = [&](std::size_t i) { return std::isdigit(static_cast<unsigned char>(name[i])) != 0; };
    return name.size() >= 4 && (name[0] == 's' || name[0] == 'S') && digit(1) && digit(2) && digit(3) &&
           (name.size() == 4 || !digit(4));
}

/// The requests to read again, by their place in `list`: kept by the game, and read from another file than `wanted` names now
/// (the redirect's file for the path, "" the game's own). `held` follows the commit: what was let go of is forgotten.
inline std::vector<std::size_t> ToReadAgain(const std::vector<Request>& list, const std::function<std::wstring(const std::string&)>& wanted,
                                            Files& held) {
    std::vector<std::size_t> out;
    Files now;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Request& r = list[i];
        if (r.state == 0 || !IsStageArchive(r.path)) continue;
        std::string key = r.path;
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const std::wstring want = wanted(r.path);
        if (r.state == 3) {
            const auto it = held.find(key);
            if ((it == held.end() ? std::wstring() : it->second) != want) out.push_back(i);
        }
        now[key] = want;
    }
    held = std::move(now);
    return out;
}

}  // namespace rmre5::stagefiles
