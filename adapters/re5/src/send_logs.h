#pragma once

// Test builds' logs (the user's picks in the Online: What's Next workshop, 2026-12-09, T2 "upload": one press uploads the bug
// report's ZIP, the tester sees LOGS SENT and a short code; T3 "auto": every online session's logs and every crash's go by
// themselves, a notice the first time and an off switch). What an upload holds and how its answer is read: the ZIP's text
// files with the Windows user name out of their paths, kept under 10 MB (adapter.log and adapter.prev.log whole,
// rm_events.jsonl cut to its last part first), never leaderboard.json, the meta the service reads (x-rm-meta), its replies,
// the outbox's limit, a crash told from the previous start's log, and an online session's end. send_logs_net.cpp packs and
// sends on a thread of its own; send_logs_drive.inc (mod.cpp) drives them. No game code and no network here.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace rmre5::sendlogs {

// ---- what an upload is --------------------------------------------------------------------------------------------------
inline constexpr char kSession[] = "session";    // an online session ended (T3)
inline constexpr char kCrash[] = "crash";        // the start after a crash (T3)
inline constexpr char kPrevious[] = "previous";  // a session the game closed on, at the next start (T3)
inline constexpr char kButton[] = "button";      // SEND LOGS NOW (T2)
/// Sent by itself (SEND LOGS on AUTO, after the first time's notice), not by a press.
inline bool Automatic(std::string_view kind) { return kind != kButton; }

inline constexpr char kUploadPath[] = "/functions/v1/upload-logs";
inline constexpr std::uint64_t kCapBytes = 10ull * 1024 * 1024;  // the user's 10 MB
inline constexpr std::size_t kOutboxKeep = 5;                      // failed uploads kept to retry, the oldest dropped

// ---- the Windows user name out of the paths -----------------------------------------------------------------------------
namespace detail {
inline char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
inline bool Separator(char c) { return c == '\\' || c == '/'; }
inline std::string_view FileName(std::string_view name) {
    const std::size_t slash = name.find_last_of("\\/");
    return slash == std::string_view::npos ? name : name.substr(slash + 1);
}
inline bool SameAt(std::string_view text, std::size_t at, std::string_view word) {
    if (at + word.size() > text.size()) return false;
    for (std::size_t i = 0; i < word.size(); ++i) {
        if (Lower(text[at + i]) != Lower(word[i])) return false;
    }
    return true;
}
// A folder's name ends here: a separator, the text's end, or what can't be part of a name in a log's path.
inline bool EndsName(std::string_view text, std::size_t at) {
    if (at >= text.size()) return true;
    switch (text[at]) {
        case '\\': case '/': case '"': case '\'': case ' ': case '\t': case '\r': case '\n': case ',': case ';': case ')':
        case ']': case '}': case '>': case '<': case '|': case ':': case '\0': return true;
        default: return false;
    }
}
// `at` starts a name right after "Users" and its separators (C:\Users\<name>, C:/users//<name>, JSON's C:\\Users\\<name>).
inline bool AfterUsers(std::string_view text, std::size_t at) {
    std::size_t i = at;
    if (i == 0 || !Separator(text[i - 1])) return false;
    while (i > 0 && Separator(text[i - 1])) --i;
    return i >= 5 && SameAt(text, i - 5, "users");
}
}  // namespace detail

/// The user's name from their profile folder ("C:\Users\rober" -> "rober", Proton's "C:\users\steamuser" -> "steamuser").
inline std::string UserFromProfile(std::string_view profile) {
    while (!profile.empty() && detail::Separator(profile.back())) profile.remove_suffix(1);
    const std::size_t slash = profile.find_last_of("\\/");
    if (slash == std::string_view::npos) return {};
    return std::string(profile.substr(slash + 1));
}

/// `text` with the Windows user name out of its paths (the user's decision, 2026-12-09: "the Windows user name in paths becomes
/// USER"): C:\Users\<name>\ as C:\Users\USER\ (either slash, any case, JSON's doubled backslashes), and a name of three
/// characters or more wherever a path has it as a folder of its own (\<name>\, /<name>/). A longer folder name that starts
/// with it (\<name>.old\) stays.
inline std::string Scrub(std::string_view text, std::string_view user) {
    if (user.empty() || (user.size() == 4 && detail::SameAt(user, 0, "user"))) return std::string(text);
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        if (i > 0 && detail::Separator(text[i - 1]) && detail::Lower(text[i]) == detail::Lower(user[0]) && detail::SameAt(text, i, user) &&
            detail::EndsName(text, i + user.size()) && (user.size() >= 3 || detail::AfterUsers(text, i))) {
            out += "USER";
            i += user.size();
            continue;
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

// ---- 10 MB at most --------------------------------------------------------------------------------------------------------
/// A file in the upload's ZIP: its archive path ("logs/adapter.log") and its bytes.
struct Part {
    std::string name;
    std::string data;
};

/// The stored ZIP's size for these parts (rm::WriteStoredZip: a 30-byte local header and a 46-byte central record per file,
/// each with its name, and the 22-byte end record).
inline std::uint64_t ZipBytes(const std::vector<Part>& parts) {
    std::uint64_t total = 22;
    for (const Part& p : parts) total += 76 + 2 * static_cast<std::uint64_t>(p.name.size()) + p.data.size();
    return total;
}

/// Never in an upload: the leaderboards' secret (the user's decision).
inline bool Forbidden(std::string_view fileName) {
    std::string lower(fileName);
    for (char& c : lower) c = detail::Lower(c);
    return lower == "leaderboard.json";
}

// ---- a crash dump (crash.cpp writes crash-<time>.dmp beside the logs; the Next Improvements workshop, 2026-12-10, T1) -------
namespace detail {
// `word` at `at`: a byte a letter (`step` 1) or two (UTF-16LE, `step` 2, each high byte 0), any case.
inline bool BytesAt(std::string_view data, std::size_t at, std::string_view word, std::size_t step) {
    if (word.empty() || at + word.size() * step > data.size()) return false;
    for (std::size_t i = 0; i < word.size(); ++i) {
        if (Lower(data[at + i * step]) != Lower(word[i])) return false;
        if (step == 2 && data[at + i * step + 1] != '\0') return false;
    }
    return true;
}
// "2026-12-10 14:03:09..." (a log's first line) or "crash-20261210-140309.dmp" as "20261210140309"; "" neither.
inline std::string Digits14(std::string_view text) {
    std::string out;
    for (char c : text) {
        if (c >= '0' && c <= '9') out.push_back(c);
        if (out.size() == 14) return out;
    }
    return {};
}
}  // namespace detail

/// A binary file can't lose bytes (a minidump's offsets point into it), so names are overwritten in place, letter for letter,
/// as X: the Windows user name where a path has it as a folder (after a separator, as Scrub finds it; a name under three
/// letters only right after "Users"), and each secret (the leaderboards', which must never be sent) wherever it is. Both as
/// text and as UTF-16 (a minidump's module paths), any case. Returns how many were overwritten.
inline int ScrubBytes(std::string& data, const std::vector<std::string>& users, const std::vector<std::string>& secrets) {
    int count = 0;
    const auto blank = [&](std::size_t at, std::size_t letters, std::size_t step) {
        for (std::size_t i = 0; i < letters; ++i) data[at + i * step] = 'X';
        ++count;
    };
    for (const std::size_t step : {std::size_t{1}, std::size_t{2}}) {
        for (const std::string& secret : secrets) {
            if (secret.size() < 8) continue;  // a short one would match by chance
            for (std::size_t at = 0; at + secret.size() * step <= data.size(); ++at) {
                if (detail::BytesAt(data, at, secret, step)) blank(at, secret.size(), step);
            }
        }
        for (const std::string& user : users) {
            if (user.empty() || (user.size() == 4 && detail::SameAt(user, 0, "user"))) continue;
            for (std::size_t at = step; at + user.size() * step <= data.size(); ++at) {
                if (!detail::Separator(data[at - step]) || (step == 2 && data[at - 1] != '\0')) continue;
                if (!detail::BytesAt(data, at, user, step)) continue;
                const std::size_t end = at + user.size() * step;  // the folder's name ends there (not "roberta", "rober.old")
                if (!detail::EndsName(data, end) || (step == 2 && end + 1 < data.size() && data[end + 1] != '\0')) continue;
                if (user.size() < 3 && !(at >= 6 * step && detail::BytesAt(data, at - 6 * step, "users", step))) continue;
                blank(at, user.size(), step);
            }
        }
    }
    return count;
}

/// Whether an upload of this kind carries the previous start's crash dump: the crash report (the start's check after a crash)
/// and SEND LOGS NOW, never a session's own uploads (they'd send the same dump again, in the 10 MB of their own logs).
inline bool CarriesCrashDump(std::string_view kind) { return kind == kCrash || kind == kButton; }

/// Whether ScrubBytes can take these names out of a dump: plain ASCII only. A name with other letters is UTF-8 here, but
/// a dump holds it as UTF-16 or in the ANSI code page, which no letter-for-letter match finds: such a dump stays home.
inline bool ScrubbableNames(const std::vector<std::string>& users) {
    return std::all_of(users.begin(), users.end(), [](const std::string& u) {
        return std::all_of(u.begin(), u.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    });
}

/// The crash dump an upload carries: the newest crash-<time>.dmp written during the previous start (its time at or after the
/// previous log's first line, and before this start's), so a dump goes with the crash it belongs to. "" none.
inline std::string PickCrashDump(const std::vector<std::string>& files, std::string_view previousLogHead, std::string_view logHead) {
    const std::string from = detail::Digits14(previousLogHead);
    const std::string until = detail::Digits14(logHead);
    if (from.empty()) return {};
    std::string best, bestStamp;
    for (const std::string& file : files) {
        const std::string_view name = detail::FileName(file);
        if (name.size() < 10 || name.substr(0, 6) != "crash-" || name.substr(name.size() - 4) != ".dmp") continue;
        const std::string stamp = detail::Digits14(name);
        if (stamp.empty() || stamp < from || (!until.empty() && stamp > until) || stamp <= bestStamp) continue;
        best = std::string(name);
        bestStamp = stamp;
    }
    return best;
}

namespace detail {
// "rm_events.<n>.jsonl": n (older the higher); -1 not one.
inline long long EventsNumber(std::string_view name) {
    const std::string_view file = FileName(name);
    if (file.size() < 16 || file.substr(0, 10) != "rm_events." || file.substr(file.size() - 6) != ".jsonl") return -1;
    const std::string_view digits = file.substr(10, file.size() - 16);
    if (digits.empty() || digits.size() > 6) return -1;
    long long n = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return -1;
        n = n * 10 + (c - '0');
    }
    return n;
}
// "adapter-<seconds>.log" (an earlier start's log, log.cpp): its seconds (older the lower); -1 not one.
inline long long ArchivedLogTime(std::string_view name) {
    const std::string_view file = FileName(name);
    if (file.size() < 13 || file.substr(0, 8) != "adapter-" || file.substr(file.size() - 4) != ".log") return -1;
    const std::string_view digits = file.substr(8, file.size() - 12);
    if (digits.empty() || digits.size() > 18) return -1;
    long long n = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return -1;
        n = n * 10 + (c - '0');
    }
    return n;
}
inline std::string Megabytes(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}
}  // namespace detail

inline bool WholeLog(std::string_view name) {
    const std::string_view file = detail::FileName(name);
    return file == "adapter.log" || file == "adapter.prev.log";
}

/// `data`'s last part of at most `keep` bytes (its marker line included), from a line's start, its first line saying what
/// was left out (a JSON line in a .jsonl). Empty when not even the marker fits.
inline std::string LastPart(std::string_view data, std::uint64_t keep, bool jsonl) {
    if (data.size() <= keep) return std::string(data);
    const auto marker = [&](std::uint64_t cut) {
        const std::string what = "the first " + std::to_string(cut) + " bytes were left out (the 10 MB cap)";
        return jsonl ? "{\"event\":\"trimmed\",\"note\":\"" + what + "\"}\n" : "[trimmed: " + what + "]\n";
    };
    const std::uint64_t room = marker(data.size()).size();
    if (keep <= room) return {};
    std::size_t from = data.size() - static_cast<std::size_t>(keep - room);
    const std::size_t line = data.find('\n', from > 0 ? from - 1 : 0);  // the next line's start (a cut line is left out)
    if (line == std::string_view::npos) return {};
    from = line + 1;
    return marker(from) + std::string(data.substr(from));
}

/// Keeps `parts` under `cap` (the user's decision: 10 MB at most; adapter.log and adapter.prev.log kept whole, rm_events.jsonl
/// cut to its last part first). In order: the older event files go (the oldest first), rm_events.jsonl is cut down to its
/// last MB, the earlier starts' logs go (the oldest first), rm_events.jsonl is cut further, any other file goes (the
/// biggest first), and only then adapter.prev.log, then adapter.log, are cut to their last part. Returns what it did.
inline std::vector<std::string> FitToCap(std::vector<Part>& parts, std::uint64_t cap = kCapBytes) {
    std::vector<std::string> notes;
    const auto over = [&]() -> std::uint64_t {
        const std::uint64_t size = ZipBytes(parts);
        return size > cap ? size - cap : 0;
    };
    const auto drop = [&](std::size_t i) {
        notes.push_back(parts[i].name + ": left out (" + detail::Megabytes(parts[i].data.size()) + ", the 10 MB cap)");
        parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(i));
    };
    const auto cut = [&](std::size_t i, std::uint64_t floor) {
        Part& p = parts[i];
        const std::uint64_t excess = over();
        if (excess == 0 || p.data.size() <= floor) return;
        const std::uint64_t keep = p.data.size() > excess ? std::max<std::uint64_t>(floor, p.data.size() - excess) : floor;
        const bool jsonl = p.name.size() >= 6 && p.name.substr(p.name.size() - 6) == ".jsonl";
        const std::size_t before = p.data.size();
        p.data = LastPart(p.data, keep, jsonl);
        if (p.data.empty()) {
            notes.push_back(p.name + ": left out (" + detail::Megabytes(before) + ", the 10 MB cap)");
            parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            notes.push_back(p.name + ": its last " + detail::Megabytes(p.data.size()) + " of " + detail::Megabytes(before) + " (the 10 MB cap)");
        }
    };
    const auto find = [&](std::string_view file) -> std::ptrdiff_t {
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (detail::FileName(parts[i].name) == file) return static_cast<std::ptrdiff_t>(i);
        }
        return -1;
    };
    // The oldest of a kind: the highest events number, the lowest archived log time.
    const auto oldest = [&](auto key, bool highest) -> std::ptrdiff_t {
        std::ptrdiff_t best = -1;
        long long bestKey = 0;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const long long k = key(parts[i].name);
            if (k < 0) continue;
            if (best < 0 || (highest ? k > bestKey : k < bestKey)) {
                best = static_cast<std::ptrdiff_t>(i);
                bestKey = k;
            }
        }
        return best;
    };
    constexpr std::uint64_t kEventsFloor = 1024 * 1024;
    while (over() > 0) {
        const auto i = oldest(detail::EventsNumber, true);
        if (i < 0) break;
        drop(static_cast<std::size_t>(i));
    }
    if (const auto i = find("rm_events.jsonl"); i >= 0 && over() > 0) cut(static_cast<std::size_t>(i), kEventsFloor);
    while (over() > 0) {
        const auto i = oldest(detail::ArchivedLogTime, false);
        if (i < 0) break;
        drop(static_cast<std::size_t>(i));
    }
    if (const auto i = find("rm_events.jsonl"); i >= 0 && over() > 0) cut(static_cast<std::size_t>(i), 0);
    while (over() > 0) {
        std::ptrdiff_t biggest = -1;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (WholeLog(parts[i].name)) continue;
            if (biggest < 0 || parts[i].data.size() > parts[static_cast<std::size_t>(biggest)].data.size()) biggest = static_cast<std::ptrdiff_t>(i);
        }
        if (biggest < 0) break;
        drop(static_cast<std::size_t>(biggest));
    }
    for (const char* file : {"adapter.prev.log", "adapter.log"}) {
        if (const auto i = find(file); i >= 0 && over() > 0) cut(static_cast<std::size_t>(i), 0);
    }
    return notes;
}

// ---- the meta (x-rm-meta) -------------------------------------------------------------------------------------------------
/// What each upload carries (the user's decision: the tester's Steam name, version, DLL hash, host or guest, the partner,
/// arenas played and how the session ended; both PCs of one session paired by the Steam lobby id).
struct Meta {
    std::string install;  // a random id kept in its own file (install_id.txt)
    std::string steam;
    std::string version;
    std::string dll;      // the DLL's own SHA-256, its first 16 hex digits
    std::string kind;     // kSession, kCrash, kPrevious, kButton
    std::string role;     // "host", "guest" or ""
    std::string partner;  // the partner's Steam name ("" unknown)
    std::string lobby;    // the session's Steam lobby id in decimal ("" none)
    std::string ended;    // how the session ended, in words
    int arenas = 0;
    nlohmann::json tests = nlohmann::json::array();  // [{"id","mark"}] (test_checks.h UploadTests)
    std::string at;       // UTC, ISO 8601
};

inline nlohmann::json MetaJson(const Meta& m) {
    return {{"install", m.install}, {"steam", m.steam}, {"version", m.version}, {"dll", m.dll},      {"kind", m.kind},
            {"role", m.role},       {"partner", m.partner}, {"lobby", m.lobby},  {"ended", m.ended}, {"arenas", m.arenas},
            {"tests", m.tests.is_array() ? m.tests : nlohmann::json::array()},   {"at", m.at}};
}

/// UTF-8 JSON on one line; a name that is not UTF-8 has its bad bytes replaced rather than throwing.
inline std::string MetaText(const nlohmann::json& meta) { return meta.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace); }

inline std::string Base64(std::string_view bytes) {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const auto v = (static_cast<unsigned char>(bytes[i]) << 16) | (static_cast<unsigned char>(bytes[i + 1]) << 8) |
                       static_cast<unsigned char>(bytes[i + 2]);
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += kAlphabet[(v >> 6) & 63];
        out += kAlphabet[v & 63];
    }
    if (i + 1 == bytes.size()) {
        const auto v = static_cast<unsigned char>(bytes[i]) << 16;
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += "==";
    } else if (i + 2 == bytes.size()) {
        const auto v = (static_cast<unsigned char>(bytes[i]) << 16) | (static_cast<unsigned char>(bytes[i + 1]) << 8);
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += kAlphabet[(v >> 6) & 63];
        out += '=';
    }
    return out;
}

/// UTC time as ISO 8601 ("2026-12-09T15:30:12Z") and its day ("2026-12-09"), from Unix seconds (days from civil, Howard
/// Hinnant's algorithm).
inline std::string IsoTime(std::int64_t unixSeconds, bool dayOnly = false) {
    const std::int64_t days = unixSeconds >= 0 ? unixSeconds / 86400 : (unixSeconds - 86399) / 86400;
    const std::int64_t secs = unixSeconds - days * 86400;
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::int64_t doe = z - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
    const std::int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char text[32];
    if (dayOnly) {
        std::snprintf(text, sizeof(text), "%04lld-%02lld-%02lld", static_cast<long long>(y), static_cast<long long>(m), static_cast<long long>(d));
    } else {
        std::snprintf(text, sizeof(text), "%04lld-%02lld-%02lldT%02lld:%02lld:%02lldZ", static_cast<long long>(y), static_cast<long long>(m),
                      static_cast<long long>(d), static_cast<long long>(secs / 3600), static_cast<long long>(secs / 60 % 60),
                      static_cast<long long>(secs % 60));
    }
    return text;
}

/// The install's id (Meta::install): 16 random bytes as a version 4 UUID ("1b4e28ba-2fa1-41d2-883f-0016d3cca427").
inline std::string Uuid(const std::uint8_t (&random)[16]) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::uint8_t b[16];
    std::copy(std::begin(random), std::end(random), b);
    b[6] = static_cast<std::uint8_t>((b[6] & 0x0F) | 0x40);  // version 4
    b[8] = static_cast<std::uint8_t>((b[8] & 0x3F) | 0x80);  // RFC 4122 variant
    std::string out;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out += '-';
        out += kHex[b[i] >> 4];
        out += kHex[b[i] & 15];
    }
    return out;
}
/// A kept id read back: 36 characters, hex digits and its four dashes (anything else: make a new one).
inline bool ValidUuid(std::string_view text) {
    if (text.size() != 36) return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

// ---- the service's answer -------------------------------------------------------------------------------------------------
enum class Answer {
    Sent,      // 201: the code to say on Discord
    Drop,      // 400 or 413: never again (logged why)
    NotToday,  // 429: over 20 today for this install; nothing more until tomorrow (UTC)
    Retry,     // anything else: kept in the outbox, tried again at the next start or menu visit
};
struct Reply {
    Answer answer = Answer::Retry;
    std::string code;  // "K7Q2"
    std::string id;
    std::string why;   // in words, for the log and the strip
};

/// `status` 0: no answer at all (`error` says why).
inline Reply ReadReply(int status, std::string_view body, std::string_view error = {}) {
    Reply r;
    const nlohmann::json json = nlohmann::json::parse(body.begin(), body.end(), nullptr, false);
    const auto field = [&](const char* key) {
        return json.is_object() && json.contains(key) && json[key].is_string() ? json[key].get<std::string>() : std::string();
    };
    if (status == 200 || status == 201) {
        r.answer = Answer::Sent;
        r.code = field("code");
        r.id = field("id");
        if (r.code.empty()) r.why = "sent, but the answer had no code";
        return r;
    }
    if (status == 400) {
        r.answer = Answer::Drop;
        r.why = field("error");
        // Not the service's own answer (its JSON) but the gateway's page: the request itself was refused, its meta header
        // too big (desk flamethrower, 2026-12-28: 247 test checks in it).
        if (r.why.empty()) r.why = json.is_object() ? "the service refused them (400)" : "the service's gateway refused them (400, not the service's answer: the meta too big?)";
        return r;
    }
    if (status == 413) {
        r.answer = Answer::Drop;
        r.why = "too big for the service (413)";
        return r;
    }
    if (status == 429) {
        r.answer = Answer::NotToday;
        r.why = "20 uploads today already (429)";
        return r;
    }
    r.answer = Answer::Retry;
    r.why = status == 0 ? (error.empty() ? std::string("no answer") : std::string(error)) : "the service answered " + std::to_string(status);
    return r;
}

// ---- the outbox -----------------------------------------------------------------------------------------------------------
/// An outbox entry's name: its UTC time, to the millisecond, and its kind ("20261209-153012-123-session"); names sort oldest
/// first.
inline std::string EntryName(std::int64_t unixMs, std::string_view kind) {
    const std::string iso = IsoTime(unixMs / 1000);  // 2026-12-09T15:30:12Z
    char text[64];
    std::snprintf(text, sizeof(text), "%.4s%.2s%.2s-%.2s%.2s%.2s-%03d-", iso.c_str(), iso.c_str() + 5, iso.c_str() + 8, iso.c_str() + 11,
                  iso.c_str() + 14, iso.c_str() + 17, static_cast<int>(unixMs % 1000));
    return text + std::string(kind);
}
/// The kind an entry's name ends with ("" not one of ours).
inline std::string EntryKind(std::string_view name) {
    const std::size_t dash = name.find_last_of('-');
    if (dash == std::string_view::npos) return {};
    const std::string_view kind = name.substr(dash + 1);
    for (const char* k : {kSession, kCrash, kPrevious, kButton}) {
        if (kind == k) return std::string(kind);
    }
    return {};
}
/// The entries beyond the newest `keep` (the oldest), to delete.
inline std::vector<std::string> Overflow(std::vector<std::string> names, std::size_t keep = kOutboxKeep) {
    std::sort(names.begin(), names.end());
    if (names.size() <= keep) return {};
    names.resize(names.size() - keep);
    return names;
}

// ---- a crash, from the previous start's log (crash.cpp's lines; dllmain's "process detach (process exit)") -----------------
struct LastExit {
    bool known = false;    // there was a log to read
    bool crashed = false;
    // A real crash: the mod's crash filter or the game's fatal error wrote it (the Cheaters workshop, 2026-12-17: "A real crash
    // (the mod's crash file) gives the fight back as it was before it, as today; Alt+F4 and the Task Manager count as
    // leaving"). A game closed without its exit (the Task Manager, a freeze closed) is no real crash.
    bool real = false;
    std::string why;
};
inline LastExit ReadPreviousLog(std::string_view text) {
    LastExit exit;
    if (text.find_first_not_of(" \t\r\n") == std::string_view::npos) return exit;
    exit.known = true;
    const auto lineOf = [&](std::size_t at, std::size_t from, std::size_t limit) {
        const std::size_t end = text.find_first_of("\r\n", at);
        std::string line(text.substr(from, std::min<std::size_t>((end == std::string_view::npos ? text.size() : end) - from, limit)));
        return line;
    };
    if (const std::size_t at = text.find("UNHANDLED exception"); at != std::string_view::npos) {
        exit.crashed = true;
        exit.real = true;
        std::string line = lineOf(at, at, 120);
        if (const std::size_t info = line.find(" info="); info != std::string::npos) line.resize(info);
        exit.why = "the game crashed: " + line;
        return exit;
    }
    if (const std::size_t at = text.find("game fatal error (the game shows it and exits): "); at != std::string_view::npos) {
        exit.crashed = true;
        exit.real = true;
        exit.why = "the game's fatal error: " + lineOf(at, at + 48, 120);
        return exit;
    }
    if (text.find("game fatal error") != std::string_view::npos) {
        exit.crashed = true;
        exit.real = true;
        exit.why = "the game's fatal error";
        return exit;
    }
    if (text.find("process detach (process exit)") != std::string_view::npos) return exit;  // a clean exit
    exit.crashed = true;
    const std::size_t froze = text.rfind("hang watchdog: no frame");
    const std::size_t again = text.rfind("hang watchdog: frames again");
    exit.why = froze != std::string_view::npos && (again == std::string_view::npos || again < froze)
                   ? "the game froze and was closed (no exit in its log)"
                   : "the game closed without its exit (a crash, or the process ended)";
    return exit;
}

// ---- the partner's Steam name in the lobby's member data -------------------------------------------------------------------
/// Printable ASCII for Steam's lobby data (online_sessions reads printable ASCII only): '%', controls and the bytes past
/// ASCII as %XX. At most 128 bytes of the name.
inline std::string EncodeName(std::string_view name) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char ch : name.substr(0, std::min<std::size_t>(name.size(), 128))) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c > 0x7E || c == '%') {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        } else {
            out += ch;
        }
    }
    return out;
}
inline std::string DecodeName(std::string_view text) {
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && hex(text[i + 1]) >= 0 && hex(text[i + 2]) >= 0) {
            out += static_cast<char>(hex(text[i + 1]) * 16 + hex(text[i + 2]));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

// ---- an online session, start to end (T3: "every online session's logs") ---------------------------------------------------
/// What the game thread sees each tick (send_logs_drive.inc).
struct SessionTick {
    bool inMatch = false;   // in a Rogue online match (a session starts with its first)
    bool online = false;    // the online flow still on: its lobby, a map travel, a match
    bool atMenus = false;   // the Play menu at input, no match
    bool host = false;      // this machine hosts (known only once the arena's exchange is armed, a few s in)
    std::uint64_t lobby = 0;  // the Steam lobby (both machines of a session see the same)
    std::uint64_t epoch = 0;  // the arena epoch this machine is bound to (the same on both; 0 none yet)
    std::string partner;
    int arena = 0;          // the run's arena number
    bool fighting = false;  // that arena under way (both machines: its fight began)
    std::string stopped;    // the arena was stopped: why ("" not)
    bool wipe = false;      // a team wipe
    bool finished = false;  // the run's end
};

struct Session {
    bool host = false;
    std::uint64_t lobby = 0;
    std::uint64_t epoch = 0;  // its first arena's epoch
    std::string partner;
    std::vector<int> arenas;  // the arenas fought, by number
    std::string ended;        // how it ended, in words ("" not yet)
    int rank = 0;             // what `ended` is: 3 the run's end, 2 a team wipe, 1 a stop; 0 none yet
    std::string role;         // an online try's kept in the session file (online_try.h): "host", "guest" or "none" (never
                              // known); "" a session's, read from `host`
};
/// The upload's role: a try's own ("none" is the service's ""), else a session's by `host`.
inline std::string RoleOf(const Session& s) {
    return s.role == "none" ? std::string() : !s.role.empty() ? s.role : s.host ? std::string("host") : std::string("guest");
}

inline nlohmann::json SessionJson(const Session& s) {
    return {{"host", s.host}, {"lobby", s.lobby ? std::to_string(s.lobby) : std::string()}, {"partner", s.partner},
            {"arenas", s.arenas}, {"ended", s.ended}, {"rank", s.rank},
            {"epoch", s.epoch ? std::to_string(s.epoch) : std::string()}, {"role", s.role}};
}
/// The upload's `lobby`, what the desk pairs a session's two sides by: the Steam lobby, else (it could not be read: every
/// session of 2026-12-09 evening) the first arena's epoch, which both machines hold.
inline std::string PairKey(const Session& s) {
    return s.lobby ? std::to_string(s.lobby) : s.epoch ? std::to_string(s.epoch) : std::string();
}
inline Session SessionFromJson(const nlohmann::json& json) {
    Session s;
    if (!json.is_object()) return s;
    s.host = json.value("host", false);
    const std::string lobby = json.value("lobby", std::string());
    for (const char c : lobby) {
        if (c < '0' || c > '9' || s.lobby > (UINT64_MAX - 9) / 10) {
            s.lobby = 0;
            break;
        }
        s.lobby = s.lobby * 10 + static_cast<std::uint64_t>(c - '0');
    }
    s.partner = json.value("partner", std::string());
    for (const char c : json.value("epoch", std::string())) {
        if (c < '0' || c > '9' || s.epoch > (UINT64_MAX - 9) / 10) {
            s.epoch = 0;
            break;
        }
        s.epoch = s.epoch * 10 + static_cast<std::uint64_t>(c - '0');
    }
    if (const auto a = json.find("arenas"); a != json.end() && a->is_array()) {
        for (const auto& n : *a) {
            if (n.is_number_integer()) s.arenas.push_back(n.get<int>());
        }
    }
    s.ended = json.value("ended", std::string());
    s.rank = json.value("rank", 0);
    s.role = json.value("role", std::string());
    if (s.role != "host" && s.role != "guest" && s.role != "none") s.role.clear();
    return s;
}

/// Worth an upload (the user's decision: back at the menus after the run's end, an arena stop, a drop, a team wipe, or
/// leaving after at least one arena): an arena fought, or it ended by itself.
inline bool WorthSending(const Session& s) { return !s.arenas.empty() || s.rank > 0; }

class SessionWatch {
public:
    enum class Step { None, Started, Changed, Ended };

    /// One tick. Started and Changed: the session to keep in case the game closes (kPrevious); Ended: session() is the one
    /// that ended (a new one starts at a later tick).
    Step Observe(const SessionTick& t) {
        if (!active_) {
            if (!t.inMatch) return Step::None;
            active_ = true;
            s_ = Session{};
            s_.host = t.host;
            s_.lobby = t.lobby;
            s_.epoch = t.epoch;
            s_.partner = t.partner;
            Note(t);
            return Step::Started;
        }
        if (t.lobby != 0 && s_.lobby != 0 && t.lobby != s_.lobby) {
            if (s_.ended.empty()) s_.ended = "left for another lobby" + AfterArenas();
            active_ = false;
            return Step::Ended;
        }
        const bool changed = Note(t);
        if (!t.online && !t.inMatch && t.atMenus) {
            if (s_.ended.empty()) s_.ended = s_.arenas.empty() ? std::string("left before an arena") : "left" + AfterArenas();
            active_ = false;
            return Step::Ended;
        }
        return changed ? Step::Changed : Step::None;
    }
    bool active() const { return active_; }
    const Session& session() const { return s_; }
    /// The game closed on it (kPrevious, at the next start): how it ended in words.
    static std::string ClosedOn(const Session& s) {
        const std::string last = s.arenas.empty() ? std::string() : " (arena " + std::to_string(s.arenas.back()) + ")";
        return s.ended.empty() ? "the game closed during the session" + last : s.ended + "; the game closed before its logs went";
    }

private:
    std::string AfterArenas() const {
        return s_.arenas.empty() ? std::string() : " after arena " + std::to_string(s_.arenas.back());
    }
    bool Note(const SessionTick& t) {
        bool changed = false;
        // The host learns it hosts a few seconds after its first match tick (2026-12-09: both hosts' uploads said
        // "guest", so the desk showed "? hosts" and "host: not sent").
        if (t.host && !s_.host) {
            s_.host = true;
            changed = true;
        }
        if (t.epoch && !s_.epoch) {
            s_.epoch = t.epoch;
            changed = true;
        }
        if (t.lobby != 0 && s_.lobby == 0) {
            s_.lobby = t.lobby;
            changed = true;
        }
        if (!t.partner.empty() && s_.partner.empty()) {
            s_.partner = t.partner;
            changed = true;
        }
        if (t.fighting && t.arena > 0 && std::find(s_.arenas.begin(), s_.arenas.end(), t.arena) == s_.arenas.end()) {
            s_.arenas.push_back(t.arena);
            changed = true;
        }
        const std::string at = t.arena > 0 ? " at arena " + std::to_string(t.arena) : std::string();
        int rank = 0;
        std::string ended;
        if (t.finished) {
            rank = 3;
            ended = "the run's end" + (t.arena > 0 ? " after arena " + std::to_string(t.arena) : std::string());
        } else if (t.wipe) {
            rank = 2;
            ended = "a team wipe" + at;
        } else if (!t.stopped.empty()) {
            rank = 1;
            ended = "stopped" + at + ": " + t.stopped;
        }
        if (rank > s_.rank) {
            s_.rank = rank;
            s_.ended = ended;
            changed = true;
        }
        return changed;
    }

    bool active_ = false;
    Session s_;
};

/// A public build's online upload (the Online: The Next Things workshop's P1: "this try's logs"): only the lines of the log
/// whose time ("YYYY-MM-DD HH:MM:SS", the logger's local time at each line's start) falls in [from, to]; a line with no time
/// of its own (a wrapped one) goes with the line before it. Empty `from` or `to`: that side is open.
inline std::string CutLogWindow(std::string_view log, std::string_view from, std::string_view to) {
    const auto stamp = [](std::string_view line) -> std::string_view {
        if (line.size() < 19 || line[4] != '-' || line[7] != '-' || line[10] != ' ' || line[13] != ':' || line[16] != ':') return {};
        for (const std::size_t i : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u, 11u, 12u, 14u, 15u, 17u, 18u}) {
            if (line[i] < '0' || line[i] > '9') return {};
        }
        return line.substr(0, 19);
    };
    std::string out;
    bool keep = false;
    std::size_t at = 0;
    while (at < log.size()) {
        const std::size_t end = log.find('\n', at);
        const std::size_t next = end == std::string_view::npos ? log.size() : end + 1;
        const std::string_view line = log.substr(at, next - at);
        if (const std::string_view t = stamp(line); !t.empty()) keep = (from.empty() || t >= from) && (to.empty() || t <= to);
        if (keep) out.append(line);
        at = next;
    }
    return out;
}

}  // namespace rmre5::sendlogs
