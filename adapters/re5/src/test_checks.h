#pragma once

// Test builds (the user's picks in the Online: What's Next workshop, 2026-12-09): T1 "beta", closed-beta packages turn on
// bosses and champion fights for the host's online runs (more enemy types too until 2026-12-09, now on for every host;
// ONLINE CO-OP's TEST BUILD row switches them off;
// the guest gets the host's choice from the lobby), and T4 "card", ONLINE CO-OP's TESTS: this version's online checks from
// configs/tests.json (the Rogue Desk writes it at packaging), each marked WORKED, DIDN'T or NOT TRIED; the marks are kept by
// version and check in their own file and go with the tester's next logs (send_logs.h Meta::tests). No game code here.

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/launcher.h"  // the versions' order

namespace rmre5::testbuild {

/// Test-build behaviour (the four rows, the notice, the logs sent by themselves): adapter.json "test_build", or the developer's
/// own config (developer_mode; the user's PC has it).
inline bool On(bool testBuild, bool developerMode) { return testBuild || developerMode; }

/// The host's online runs' real bosses and champion fights (Settings::onlineBosses, read live): in a test build its TEST BUILD
/// row (ON by default); else adapter.json's own, on unless it says otherwise since 2026-12-28 (desk next-things-for-online,
/// b-public "next"). adapter.json's value itself is never changed. More enemy types are on for every host since 2026-12-09
/// (Settings::onlineMoreEnemies), whatever the row says.
inline bool Bosses(bool configured, bool testBuild, bool rowOn) { return testBuild ? rowOn : configured; }

/// adapter.json's own bosses: "online_bosses" when it has one; else "online_more_enemies" (false keeps the host's runs to the
/// basic Majini, bosses too); else on (since 2026-12-28; off before).
inline bool BossesConfigured(std::optional<bool> onlineBosses, std::optional<bool> onlineMoreEnemies) {
    return onlineBosses.value_or(onlineMoreEnemies.value_or(true));
}

inline constexpr char kRowLabel[] = "TEST BUILD";
inline constexpr char kRowHelp[] = "Closed beta: your hosted runs have bosses and champion\nfights. Your partner gets your choice.";
/// The lobby's chip, on the guest's card when its host's TEST BUILD is ON (and on the host's own).
inline constexpr char kLobbyChip[] = "TEST BUILD \xC2\xB7 BOSSES \xC2\xB7 MORE ENEMIES";
/// The first time's card (T3: "a notice the first time"), before anything is sent: the page's "TEST BUILD ·" its header, the
/// rest its words. ">" for the page's "›", which the menus' fonts (Latin-1's glyphs) don't have.
inline constexpr char kNoticeHeader[] = "TEST BUILD";
inline constexpr char kNotice[] =
    "Your online sessions' logs and crashes go to the mod's\ndeveloper: the logs, your settings, the run's save and\n"
    "your Steam name. MOD SETTINGS > SEND LOGS turns it off.";

}  // namespace rmre5::testbuild

namespace rmre5::testchecks {

struct Check {
    std::string id;     // "online-bosses#1": its card on the desk and its number there
    std::string card;   // "online-bosses"
    std::string label;  // the row: "WESKER AT ARENA 4"
    std::string text;   // the help: what to do and what you should see
    // The test guide's (the Online: The Next Level workshop, T5 "ingame"; test_guide.h), from desk/check_guide.json through
    // tests-config, each optional: when the guide shows the check, the key its proof is logged under, whether it needs the
    // tester's eyes (only those are asked, on the strip and after the run: run_questions.h), and the strip's short words.
    std::string moment;
    std::string proof;
    bool eyes = false;
    std::string step;
    // The version that last changed this part (tests-config; the Questions out of the shop workshop's R1 "once", 2026-12-20):
    // a mark made in it or in a later version still stands. Empty: only this version's marks count.
    std::string since;
};

struct Sheet {
    std::string version;  // the package's ("0.3.7b"); the marks are kept by it
    std::vector<Check> checks;
};

/// configs/tests.json: {"version": "...", "checks": [{"id", "card", "label", "text"}]}, each check with the guide's optional
/// "moment", "proof", "eyes" and "step" (T5 "ingame"). A check needs its id and label; a
/// repeated id counts once (its first). Anything else (no file, not JSON): no checks, and `error` says why.
inline Sheet ParseSheet(std::string_view text, std::string* error = nullptr) {
    Sheet sheet;
    const nlohmann::json json = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!json.is_object()) {
        if (error) *error = "not a JSON object";
        return sheet;
    }
    if (json.contains("version") && json["version"].is_string()) sheet.version = json["version"].get<std::string>();
    const auto checks = json.find("checks");
    if (checks == json.end() || !checks->is_array()) {
        if (error) *error = "no checks list";
        return sheet;
    }
    std::set<std::string> seen;
    int skipped = 0;
    for (const auto& c : *checks) {
        const auto field = [&](const char* key) {
            return c.is_object() && c.contains(key) && c[key].is_string() ? c[key].get<std::string>() : std::string();
        };
        Check check{field("id"), field("card"), field("label"), field("text")};
        check.moment = field("moment");
        check.proof = field("proof");
        check.eyes = c.is_object() && c.contains("eyes") && c["eyes"].is_boolean() && c["eyes"].get<bool>();
        check.step = field("step");
        check.since = field("since");
        if (check.id.empty() || check.label.empty() || !seen.insert(check.id).second) {
            ++skipped;
            continue;
        }
        sheet.checks.push_back(std::move(check));
    }
    if (error && skipped > 0) *error = std::to_string(skipped) + " check(s) without an id or a label, or repeated";
    return sheet;
}

enum class Mark { NotTried, Worked, Didnt };

inline const char* Key(Mark m) {
    switch (m) {
        case Mark::Worked: return "worked";
        case Mark::Didnt: return "didnt";
        default: return "not_tried";
    }
}
inline const char* Word(Mark m) {
    switch (m) {
        case Mark::Worked: return "WORKED";
        case Mark::Didnt: return "DIDN'T";
        default: return "NOT TRIED";
    }
}
inline Mark FromKey(std::string_view key) {
    if (key == "worked") return Mark::Worked;
    if (key == "didnt") return Mark::Didnt;
    return Mark::NotTried;
}
/// The TESTS screen's buttons (the user's T4: "testers mark each WORKED, DIDN'T or NOT TRIED"): A worked, X didn't, Y not tried.
inline std::optional<Mark> MarkForButton(std::string_view button) {
    if (button == "A") return Mark::Worked;
    if (button == "X") return Mark::Didnt;
    if (button == "Y") return Mark::NotTried;
    return std::nullopt;
}

/// The marks by version, then check id (test_marks.json: {"0.3.7b": {"online-bosses#1": "worked"}}); NOT TRIED is not kept.
using Marks = std::map<std::string, std::map<std::string, Mark>>;

inline Marks ParseMarks(std::string_view text) {
    Marks marks;
    const nlohmann::json json = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!json.is_object()) return marks;
    for (const auto& [version, ids] : json.items()) {
        if (!ids.is_object()) continue;
        for (const auto& [id, key] : ids.items()) {
            if (!key.is_string()) continue;
            const Mark m = FromKey(key.get<std::string>());
            if (m != Mark::NotTried) marks[version][id] = m;
        }
    }
    return marks;
}
inline nlohmann::json MarksJson(const Marks& marks) {
    nlohmann::json json = nlohmann::json::object();
    for (const auto& [version, ids] : marks) {
        for (const auto& [id, m] : ids) json[version][id] = Key(m);
    }
    return json;
}
inline Mark MarkOf(const Marks& marks, const std::string& version, const std::string& id) {
    const auto v = marks.find(version);
    if (v == marks.end()) return Mark::NotTried;
    const auto m = v->second.find(id);
    return m == v->second.end() ? Mark::NotTried : m->second;
}
/// Sets one; true when it changed.
inline bool SetMark(Marks& marks, const std::string& version, const std::string& id, Mark m) {
    if (MarkOf(marks, version, id) == m) return false;
    if (m == Mark::NotTried) {
        marks[version].erase(id);
        if (marks[version].empty()) marks.erase(version);
    } else {
        marks[version][id] = m;
    }
    return true;
}
/// The mark that stands for a check, and the version it was made in (R1 "once": "WORKED counts for later versions too. It's
/// asked again only when a build changes that part, or when something you marked DIDN'T gets a fix"): this version's own,
/// else the newest one made since the part last changed. Neither: NOT TRIED.
struct Standing {
    Mark mark = Mark::NotTried;
    std::string version;
};
inline Standing StandingOf(const Marks& marks, const Sheet& sheet, const Check& c) {
    if (const Mark own = MarkOf(marks, sheet.version, c.id); own != Mark::NotTried) return {own, sheet.version};
    Standing best;
    if (c.since.empty()) return best;
    for (const auto& [version, ids] : marks) {
        const auto m = ids.find(c.id);
        if (m == ids.end() || m->second == Mark::NotTried || rm::launcher::CompareVersions(version, c.since) < 0) continue;
        if (best.mark == Mark::NotTried || rm::launcher::CompareVersions(version, best.version) > 0) best = {m->second, version};
    }
    return best;
}
/// Marks a check in this version. NOT TRIED takes back every mark that stands for it, an earlier version's too. True when
/// something changed.
inline bool SetStanding(Marks& marks, const Sheet& sheet, const Check& c, Mark m) {
    if (m != Mark::NotTried) return SetMark(marks, sheet.version, c.id, m);
    bool changed = false;
    for (Standing s = StandingOf(marks, sheet, c); s.mark != Mark::NotTried; s = StandingOf(marks, sheet, c))
        changed = SetMark(marks, s.version, c.id, Mark::NotTried) || changed;
    return changed;
}
/// The upload's "tests" fit in its meta: the meta rides in a header (x-rm-meta, base64), and Supabase's gateway answers a
/// header that big with a bare 400 before the service sees it. Desk flamethrower (2026-12-28): configs/tests.json reached 242
/// checks on 2026-12-25 and every tester build's logs were refused from then on, a crash's among them. kUploadTestsBudget is
/// the list's JSON (~8 KB in base64, half of what got through); kUploadTestsMax is the service's own limit (tester_logs.ts).
constexpr std::size_t kUploadTestsBudget = 6000;
constexpr std::size_t kUploadTestsMax = 200;
/// The upload's "tests": every check of this sheet with the mark that stands for it (NOT TRIED when none), in the sheet's
/// order. One made in an earlier version counts as this one's, so the desk's tally doesn't start over with each build.
/// Past `budget` bytes the marked ones go first (what the desk tallies), then NOT TRIED ones from the sheet's start while
/// they fit, still in the sheet's order.
inline nlohmann::json UploadTests(const Sheet& sheet, const Marks& marks, std::size_t budget = kUploadTestsBudget) {
    std::vector<nlohmann::json> entries;
    std::vector<bool> marked;
    entries.reserve(sheet.checks.size());
    for (const Check& c : sheet.checks) {
        const Mark m = StandingOf(marks, sheet, c).mark;
        entries.push_back({{"id", c.id}, {"mark", Key(m)}});
        marked.push_back(m != Mark::NotTried);
    }
    std::vector<bool> take(entries.size(), false);
    std::size_t used = 2, taken = 0;  // the brackets
    for (const bool firstMarked : {true, false})
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (marked[i] != firstMarked || taken >= kUploadTestsMax) continue;
            const std::size_t size = entries[i].dump().size() + 1;  // its comma
            if (used + size > budget) continue;
            take[i] = true;
            used += size;
            ++taken;
        }
    nlohmann::json tests = nlohmann::json::array();
    for (std::size_t i = 0; i < entries.size(); ++i)
        if (take[i]) tests.push_back(std::move(entries[i]));
    return tests;
}
/// How many of the sheet's checks are marked (WORKED or DIDN'T).
inline int MarkedCount(const Sheet& sheet, const Marks& marks) {
    int n = 0;
    for (const Check& c : sheet.checks) n += StandingOf(marks, sheet, c).mark != Mark::NotTried ? 1 : 0;
    return n;
}

}  // namespace rmre5::testchecks
