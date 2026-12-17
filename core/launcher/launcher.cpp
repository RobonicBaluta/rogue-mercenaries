#include "rm/launcher.h"

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

namespace rm::launcher {

namespace {

bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsLower(char c) { return c >= 'a' && c <= 'z'; }

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

// ---- versions ----------------------------------------------------------------------------------------------------------

std::optional<VersionKey> ParseVersion(std::string_view text) {
    // "0.3.9d", "v0.3.9d", "0.3.9d-TesterBuild": numbers with dots, then lower-case letters, then nothing or a '-' suffix.
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    const auto dash = text.find('-');
    if (dash != std::string_view::npos) text = text.substr(0, dash);
    VersionKey key;
    std::size_t i = 0;
    while (true) {
        if (i >= text.size() || !IsDigit(text[i])) return std::nullopt;
        long n = 0;
        while (i < text.size() && IsDigit(text[i])) {
            n = n * 10 + (text[i] - '0');
            if (n > 1000000) return std::nullopt;
            ++i;
        }
        key.numbers.push_back(static_cast<int>(n));
        if (i < text.size() && text[i] == '.') { ++i; continue; }
        break;
    }
    while (i < text.size() && IsLower(text[i])) key.letters.push_back(text[i++]);
    if (i != text.size() || key.numbers.size() > 6 || key.letters.size() > 3) return std::nullopt;
    return key;
}

int CompareVersions(std::string_view a, std::string_view b) {
    const auto ka = ParseVersion(a), kb = ParseVersion(b);
    if (!ka || !kb) return ka ? 1 : (kb ? -1 : 0);
    const std::size_t n = std::max(ka->numbers.size(), kb->numbers.size());
    for (std::size_t i = 0; i < n; ++i) {
        const int x = i < ka->numbers.size() ? ka->numbers[i] : 0, y = i < kb->numbers.size() ? kb->numbers[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    // "" < "a" < ... < "z" < "aa": shorter first, then alphabetical.
    if (ka->letters.size() != kb->letters.size()) return ka->letters.size() < kb->letters.size() ? -1 : 1;
    const int c = ka->letters.compare(kb->letters);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

// ---- manifests ---------------------------------------------------------------------------------------------------------

bool IsSha256(std::string_view hex) {
    return hex.size() == 64 && std::all_of(hex.begin(), hex.end(), [](char c) { return IsDigit(c) || (c >= 'a' && c <= 'f'); });
}

bool SafePath(std::string_view path) {
    if (path.empty() || path.size() > 240) return false;
    const bool rootOk = path == "dinput8.dll" || path == "modinfo.ini" || path.rfind("plugins/", 0) == 0 ||
                        path.rfind("RogueMercenaries/", 0) == 0;
    if (!rootOk) return false;
    static const char* const kReserved[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
                                            "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (part.back() == '.' || part.back() == ' ' || part.front() == ' ') return false;
        for (char c : part) {
            const auto u = static_cast<unsigned char>(c);
            if (u < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                return false;
        }
        const std::string stem = Lower(part.substr(0, part.find('.')));
        for (const char* r : kReserved) if (stem == r) return false;
        if (end == path.size()) break;
        start = end + 1;
    }
    return true;
}

namespace {

bool ReadEntries(const nlohmann::json& list, std::vector<FileEntry>& out, std::string* error) {
    if (!list.is_array()) { if (error) *error = "a file list is not a list"; return false; }
    std::set<std::string> seen;
    for (const auto& j : list) {
        if (!j.is_object()) { if (error) *error = "a file is not an object"; return false; }
        FileEntry e;
        e.path = j.value("p", std::string());
        e.sha256 = j.value("h", std::string());
        const auto size = j.find("s");
        if (size == j.end() || !size->is_number_unsigned()) { if (error) *error = "no size for " + e.path; return false; }
        e.size = size->get<std::uint64_t>();
        const auto packed = j.find("z");
        if (packed != j.end()) {
            if (!packed->is_number_unsigned()) { if (error) *error = "a bad packed size for " + e.path; return false; }
            e.packed = packed->get<std::uint64_t>();
        }
        if (const auto k = j.find("k"); k != j.end()) {
            if (!k->is_number_unsigned() || k->get<std::uint64_t>() < 1 || k->get<std::uint64_t>() > 255) {
                if (error) *error = "bad switches for " + e.path;
                return false;
            }
            e.kinds = static_cast<std::uint8_t>(k->get<std::uint64_t>());
        }
        if (!SafePath(e.path)) { if (error) *error = "an unsafe path: " + e.path; return false; }
        if (!IsSha256(e.sha256)) { if (error) *error = "no fingerprint for " + e.path; return false; }
        if (e.size > (1ull << 31) || e.packed > (1ull << 31)) { if (error) *error = "too big: " + e.path; return false; }
        // One file a path in each combination; a path can have another file in another combination.
        for (int kind = 0; kind < 8; ++kind)
            if ((e.kinds >> kind) & 1)
                if (!seen.insert(std::to_string(kind) + Lower(e.path)).second) { if (error) *error = "twice: " + e.path; return false; }
        out.push_back(std::move(e));
    }
    return true;
}

}  // namespace

namespace {
std::optional<Manifest> ParseManifestOrThrow(std::string_view json, std::string* error) {
    const auto j = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
    if (j.is_discarded() || !j.is_object()) { if (error) *error = "not JSON"; return std::nullopt; }
    Manifest m;
    m.schema = j.value("schema", 1);
    if (m.schema != 1) { if (error) *error = "a newer manifest: update the launcher"; return std::nullopt; }
    m.version = j.value("version", std::string());
    m.channel = j.value("channel", std::string());
    m.date = j.value("date", std::string());
    m.dll = j.value("dll", std::string());
    if (!ParseVersion(m.version)) { if (error) *error = "no version"; return std::nullopt; }
    if (m.channel != kTester && m.channel != kPublic) { if (error) *error = "no channel"; return std::nullopt; }
    if (!m.dll.empty() && !IsSha256(m.dll)) { if (error) *error = "a bad DLL fingerprint"; return std::nullopt; }
    if (const auto n = j.find("notes"); n != j.end() && n->is_array())
        for (const auto& line : *n) if (line.is_string()) m.notes.push_back(line.get<std::string>());
    if (const auto f = j.find("fanmaps"); f != j.end() && f->is_boolean()) m.fanMaps = f->get<bool>();
    if (!ReadEntries(j.value("files", nlohmann::json::array()), m.files, error)) return std::nullopt;
    if (m.files.empty()) { if (error) *error = "no files"; return std::nullopt; }
    return m;
}
}  // namespace

std::optional<Manifest> ParseManifest(std::string_view json, std::string* error) {
    // A field of the wrong type (a number where a text goes) throws in nlohmann's value(): refused whole like the rest.
    try {
        return ParseManifestOrThrow(json, error);
    } catch (const std::exception&) {
        if (error) *error = "a field of the wrong kind";
        return std::nullopt;
    }
}

// ---- switches ----------------------------------------------------------------------------------------------------------

namespace {

std::vector<std::string> SplitLines(std::string_view text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::size_t stop = end;
        if (stop > start && text[stop - 1] == '\r') --stop;
        out.emplace_back(text.substr(start, stop - start));
        start = end + 1;
    }
    return out;
}

std::string Trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return std::string(s.substr(a, b - a));
}

// The line is `"key": true` or `"key": false`, with or without its comma.
std::optional<bool> FlagLine(const std::string& line, std::string_view key) {
    const std::string t = Trim(line), head = "\"" + std::string(key) + "\":";
    if (t.rfind(head, 0) != 0) return std::nullopt;
    std::string rest = Trim(std::string_view(t).substr(head.size()));
    if (!rest.empty() && rest.back() == ',') rest.pop_back();
    rest = Trim(rest);
    if (rest == "true") return true;
    if (rest == "false") return false;
    return std::nullopt;
}

}  // namespace

bool AdapterFlag(std::string_view text, std::string_view key) {
    for (const auto& line : SplitLines(text))
        if (const auto v = FlagLine(line, key)) return *v;
    return false;
}

namespace {

// Where economy.json's fan_maps.enabled value starts, found the way package_release.ps1's pattern finds it:
// "fan_maps": {, then "_comment": "<text>", then "enabled": . Nothing when it is not there exactly once.
std::optional<std::size_t> FanMapsValueAt(const std::string& text) {
    const std::string head = "\"fan_maps\": {";
    std::optional<std::size_t> found;
    int count = 0;
    for (std::size_t at = text.find(head); at != std::string::npos; at = text.find(head, at + 1)) {
        ++count;
        std::size_t i = at + head.size();
        auto space = [&] { const std::size_t from = i; while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i; return i > from; };
        auto word = [&](std::string_view w) { if (text.compare(i, w.size(), w) != 0) return false; i += w.size(); return true; };
        if (!space() || !word("\"_comment\": \"")) continue;
        bool closed = false;
        for (; i < text.size(); ++i) {
            if (text[i] == '\\') { ++i; continue; }
            if (text[i] == '"') { closed = true; ++i; break; }
        }
        if (!closed || !word(",") || !space() || !word("\"enabled\": ")) continue;
        if (text.compare(i, 4, "true") == 0 || text.compare(i, 5, "false") == 0) found = i;
    }
    if (count != 1) return std::nullopt;
    return found;
}

}  // namespace

std::optional<bool> FanMapsOn(const std::string& text) {
    const auto at = FanMapsValueAt(text);
    if (!at) return std::nullopt;
    return text.compare(*at, 4, "true") == 0;
}

std::vector<FileEntry> FilesFor(const Manifest& manifest, const Switches& switches) {
    const int kind = KindOf(switches);
    std::vector<FileEntry> out;
    for (const auto& f : manifest.files)
        if ((f.kinds >> kind) & 1) out.push_back(f);
    return out;
}

// ---- the plan ----------------------------------------------------------------------------------------------------------

Plan MakePlan(const std::vector<FileEntry>& target, const std::function<std::optional<std::string>(const std::string&)>& local,
              const std::vector<Owned>& owned, const std::set<std::string>& cached) {
    Plan plan;
    std::set<std::string> wanted;
    for (const auto& f : target) {
        wanted.insert(Lower(f.path));
        const auto have = local(f.path);
        if (have && *have == f.sha256) { plan.same.push_back(f); continue; }
        if (cached.count(f.sha256)) { plan.copy.push_back(f); continue; }
        // The same blob twice (dinput8.dll and plugins\RogueMercenaries.dll) is downloaded once.
        const bool again = std::any_of(plan.fetch.begin(), plan.fetch.end(), [&](const FileEntry& e) { return e.sha256 == f.sha256; });
        plan.fetch.push_back(f);
        if (!again) plan.fetchBytes += f.packed ? f.packed : f.size;
    }
    for (const auto& o : owned) {
        if (wanted.count(Lower(o.path)) || !SafePath(o.path)) continue;
        const auto have = local(o.path);
        if (have && *have == o.sha256) plan.remove.push_back(o.path);
    }
    return plan;
}

// ---- finding the game --------------------------------------------------------------------------------------------------

namespace {

// The quoted strings of a VDF text, in order, unescaped.
std::vector<std::string> VdfStrings(std::string_view vdf) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < vdf.size(); ++i) {
        if (vdf[i] != '"') continue;
        std::string s;
        for (++i; i < vdf.size() && vdf[i] != '"'; ++i) {
            if (vdf[i] == '\\' && i + 1 < vdf.size()) {
                ++i;
                s.push_back(vdf[i] == 'n' ? '\n' : (vdf[i] == 't' ? '\t' : vdf[i]));
            } else {
                s.push_back(vdf[i]);
            }
        }
        out.push_back(std::move(s));
    }
    return out;
}

}  // namespace

std::vector<std::string> SteamLibraries(std::string_view vdf) {
    std::vector<std::string> out;
    const auto s = VdfStrings(vdf);
    for (std::size_t i = 0; i + 1 < s.size(); ++i)
        if (Lower(s[i]) == "path" && std::find(out.begin(), out.end(), s[i + 1]) == out.end()) out.push_back(s[i + 1]);
    return out;
}

std::optional<std::string> AcfInstallDir(std::string_view acf) {
    const auto s = VdfStrings(acf);
    for (std::size_t i = 0; i + 1 < s.size(); ++i)
        if (Lower(s[i]) == "installdir" && !s[i + 1].empty()) return s[i + 1];
    return std::nullopt;
}

std::string WinePath(std::string_view path) {
    if (path.empty() || path.front() != '/') return std::string(path);
    std::string out = "Z:";
    for (char c : path) out.push_back(c == '/' ? '\\' : c);
    return out;
}

std::string NewerThan(std::string_view latestJson, std::string_view installed, bool testBuild) {
    const nlohmann::json j = nlohmann::json::parse(latestJson, nullptr, false);
    if (!j.is_object()) return {};
    std::string best;
    for (const char* list : {"public", "tester"}) {
        if (list == std::string_view("tester") && !testBuild) continue;
        const auto it = j.find(list);
        if (it == j.end() || !it->is_string()) continue;
        const std::string v = it->get<std::string>();
        // A plain version only ("0.3.9e"): the card shows it, and a '-' would let the server put any text there.
        if (v.size() > 24 || v.find_first_not_of("0123456789.abcdefghijklmnopqrstuvwxyz") != std::string::npos) continue;
        if (!ParseVersion(v) || !IsNewer(v, installed)) continue;
        if (best.empty() || IsNewer(v, best)) best = v;
    }
    return best;
}

}  // namespace rm::launcher
