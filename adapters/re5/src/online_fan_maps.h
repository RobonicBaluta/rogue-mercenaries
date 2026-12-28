#pragma once

// Fan maps online (2026-12-28, desk next-things-for-online, the "Online: the next batch" workshop's M; the user's pick "The ones
// both PCs have": "the lobby swaps a list of each PC's fan maps (name and size), and the host's routes take the ones both have,
// quietly"). A fan map's key (40..91, rm/fan_maps.h) is this PC's own (its mods\Maps folder, fan_maps.json), so it never goes
// on the wire: each PC puts its maps in its lobby member data as a word of identities (its id, its Mercenaries stage, its
// archive's size and its Sub archive's), reads its partner's, and both take the same sorted list of the ones both have. Each
// PC publishes a digest of that list too: the host's routes take them only once the guest's digest is its own (both read the
// same two words). online_maps.h then gives each shared map a place in the session (wire codes 128..159), the same on both
// PCs, each its own key for it. Pure data and text; no game or network calls (fan_maps_runtime.inc drives it).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::online_fans {

constexpr std::size_t kMaxMaps = 52;        // a PC's keys 40..91
constexpr std::size_t kWordLimit = 4000;    // the lobby word's characters (Steam keeps up to 8 KB in a member's value)
constexpr std::size_t kIdLimit = 80;        // rm::fanmaps::IdOf makes at most 60 + "_s40x"
constexpr std::size_t kDigestLength = 16;

// "<id>:<stage>:<bytes>", "+<bytes>" with its Sub archive: the same map on both PCs is the same download, byte for byte in
// size. Empty for an id or stage the word cannot carry.
inline std::string Identity(std::string_view id, int stage, std::uint64_t bytes, std::uint64_t subBytes = 0) {
    if (id.empty() || id.size() > kIdLimit || stage < 0 || stage > 7 || bytes == 0) return {};
    for (const char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return {};
    std::string out(id);
    out += ':' + std::to_string(stage) + ':' + std::to_string(bytes);
    if (subBytes != 0) out += '+' + std::to_string(subBytes);
    return out;
}

inline bool Digits(std::string_view s, std::size_t most) {
    if (s.empty() || s.size() > most || (s.size() > 1 && s.front() == '0')) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

inline bool ValidIdentity(std::string_view s) {
    const std::size_t first = s.find(':');
    if (first == std::string_view::npos || first == 0 || first > kIdLimit) return false;
    for (const char c : s.substr(0, first))
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    const std::string_view rest = s.substr(first + 1);
    if (rest.size() < 3 || rest[0] < '0' || rest[0] > '7' || rest[1] != ':') return false;
    const std::string_view sizes = rest.substr(2);
    const std::size_t plus = sizes.find('+');
    if (plus == std::string_view::npos) return Digits(sizes, 12) && sizes != "0";
    return Digits(sizes.substr(0, plus), 12) && sizes.substr(0, plus) != "0" && Digits(sizes.substr(plus + 1), 12) &&
           sizes.substr(plus + 1) != "0";
}

// The lobby word: the identities sorted, each once, joined by ','; those past kWordLimit or kMaxMaps left out (the same ones
// every time: the word's order).
inline std::string Encode(std::vector<std::string> identities) {
    identities.erase(std::remove_if(identities.begin(), identities.end(), [](const std::string& s) { return !ValidIdentity(s); }),
                     identities.end());
    std::sort(identities.begin(), identities.end());
    identities.erase(std::unique(identities.begin(), identities.end()), identities.end());
    std::string out;
    std::size_t n = 0;
    for (const std::string& s : identities) {
        if (n == kMaxMaps || out.size() + (out.empty() ? 0 : 1) + s.size() > kWordLimit) break;
        if (!out.empty()) out += ',';
        out += s;
        ++n;
    }
    return out;
}

// What Encode wrote ("" is no map); nullopt for anything else (an older or another build's word, or a broken read).
inline std::optional<std::vector<std::string>> Decode(std::string_view word) {
    std::vector<std::string> out;
    if (word.empty()) return out;
    if (word.size() > kWordLimit) return std::nullopt;
    while (true) {
        const std::size_t comma = word.find(',');
        const std::string_view one = word.substr(0, comma);
        if (!ValidIdentity(one) || out.size() == kMaxMaps || (!out.empty() && !(out.back() < one))) return std::nullopt;
        out.emplace_back(one);
        if (comma == std::string_view::npos) break;
        word.remove_prefix(comma + 1);
    }
    return out;
}

// The maps both have (both lists sorted, as Decode gives them): the same list on both PCs.
inline std::vector<std::string> Shared(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    std::vector<std::string> out;
    std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
    return out;
}

// The list's digest (FNV-1a 64 over the joined list, 16 hex digits); "" for no map.
inline std::string Digest(const std::vector<std::string>& shared) {
    if (shared.empty()) return {};
    std::uint64_t h = 1469598103934665603ULL;
    const auto add = [&h](char c) {
        h ^= static_cast<unsigned char>(c);
        h *= 1099511628211ULL;
    };
    for (const std::string& s : shared) {
        for (const char c : s) add(c);
        add(',');
    }
    char text[kDigestLength + 1] = {};
    std::snprintf(text, sizeof(text), "%08x%08x", static_cast<unsigned>(h >> 32), static_cast<unsigned>(h & 0xFFFFFFFFu));
    return text;
}
inline bool ValidDigest(std::string_view s) {
    return s.size() == kDigestLength && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// Whether the host's routes may take the shared maps: both PCs read the same two words (the partner's digest is this PC's).
inline bool Agreed(const std::string& own, const std::optional<std::string>& partner) {
    return !own.empty() && partner && *partner == own;
}

}  // namespace rmre5::online_fans
