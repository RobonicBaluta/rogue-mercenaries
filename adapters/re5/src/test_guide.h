#pragma once

// The test guide (the user's picks in the Online: The Next Level workshop, 2026-12-10):
//   T5 "ingame": in tester builds a thin strip at the top names the step for this moment of the run, with two buttons for
//      WORKED and DIDN'T; between arenas the shop shows the steps just played, each marked in one press; TESTS keeps the
//      whole list; MOD SETTINGS' TEST GUIDE hides the strip.
//   T6 "desk": each upload is read for the checks its logs prove. The adapter writes one line per fact it sees, on whichever
//      machine sees it: `test proof: <key> pass|fail <detail>`. Testers mark only what needs eyes (Check::eyes), so the guide
//      asks them fewer things; a tester's DIDN'T still wins over a pass in the logs (the desk's rule).
// The pure rules: the moments, the proof line, which check the strip names, the steps just played, the shop's rows and the
// stop a continued run must meet again. The game's side is test_guide.inc; the checks and marks are test_checks.h's.

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "native_menu.h"
#include "test_checks.h"

namespace rmre5::testguide {

// ---- Moments ---------------------------------------------------------------------------------------------------------------

/// When the guide shows a check (desk/check_guide.json's "moment"): the online lobby, arena 1's first seconds, any online
/// arena, a boss arena, the RUN card, the STUCK? card, a "?" stop, and the menus after a session.
enum class Moment : std::uint8_t { None, Lobby, Arena1, Arena, Boss, RunCard, Stuck, Stop, Menus };

inline constexpr std::array<std::pair<Moment, const char*>, 8> kMoments{{{Moment::Lobby, "lobby"},
                                                                         {Moment::Arena1, "arena1"},
                                                                         {Moment::Arena, "arena"},
                                                                         {Moment::Boss, "boss"},
                                                                         {Moment::RunCard, "run_card"},
                                                                         {Moment::Stuck, "stuck"},
                                                                         {Moment::Stop, "stop"},
                                                                         {Moment::Menus, "menus"}}};

inline const char* MomentKey(Moment m) {
    for (const auto& [moment, key] : kMoments)
        if (moment == m) return key;
    return "";
}
/// An unknown or empty key is no moment: the guide never shows that check (TESTS still lists it).
inline Moment MomentFromKey(std::string_view key) {
    for (const auto& [moment, name] : kMoments)
        if (key == name) return moment;
    return Moment::None;
}
inline unsigned Bit(Moment m) { return m == Moment::None ? 0u : 1u << static_cast<unsigned>(m); }

/// When several moments are live at once, the strip names the rarer one first: a boss arena is also an arena.
inline constexpr std::array<Moment, 8> kStripOrder{{Moment::Boss, Moment::Stop, Moment::Stuck, Moment::RunCard, Moment::Arena1,
                                                    Moment::Arena, Moment::Lobby, Moment::Menus}};

// ---- The proof line ----------------------------------------------------------------------------------------------------

/// A proof's key: lower case letters, digits and '_', 1 to 40 of them (the desk reads only those).
inline bool ValidProofKey(std::string_view key) {
    if (key.empty() || key.size() > 40) return false;
    for (const char c : key)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

inline constexpr std::size_t kDetailMost = 160;

/// "test proof: <key> pass|fail <detail>": the detail on one line, printable ASCII (anything else becomes '?'), at most
/// kDetailMost characters. A key that is not valid writes "test proof: bad_key fail <the key>", so a mistake shows on the desk.
inline std::string ProofLine(std::string_view key, bool pass, std::string_view detail) {
    std::string line = "test proof: ";
    std::string clean;
    for (const char c : detail) {
        if (clean.size() >= kDetailMost) break;
        const auto u = static_cast<unsigned char>(c);
        clean += u == '\n' || u == '\r' || u == '\t' ? ' ' : (u < 0x20 || u >= 0x7F) ? '?' : c;
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    if (!ValidProofKey(key)) {
        line += "bad_key fail ";
        for (const char c : key.substr(0, 40)) line += (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7F) ? '?' : c;
        return line;
    }
    line.append(key);
    line += pass ? " pass" : " fail";
    if (!clean.empty()) line += " " + clean;
    return line;
}

/// online-work#11: a start that stopped names the side that stopped it. "timed out" fails; a message naming the host or the
/// guest passes; any other message fails too (it names no side).
inline bool StopNamesSide(std::string_view message) {
    const auto has = [&](std::string_view word) {
        for (std::size_t i = 0; i + word.size() <= message.size(); ++i) {
            bool same = true;
            for (std::size_t k = 0; k < word.size() && same; ++k) {
                const char a = message[i + k];
                same = (a >= 'A' && a <= 'Z' ? static_cast<char>(a - 'A' + 'a') : a) == word[k];
            }
            if (same) return true;
        }
        return false;
    };
    if (has("timed out")) return false;
    return has("host") || has("guest");
}

// ---- The strip -------------------------------------------------------------------------------------------------------------

/// The strip's buttons (T5 "ingame"; the user's LB+A and LB+X): LB+Y WORKED, LB+X DIDN'T. In RE5's RE4-style Type A
/// controls LB readies the knife and A slashes with it, so "hold LB, then A" is a knife attack; nothing the knife does
/// uses X or Y. XInput's bits.
inline constexpr unsigned short kPadLB = 0x0100, kPadA = 0x1000, kPadX = 0x4000, kPadY = 0x8000;
inline constexpr unsigned short kWorkedCombo = kPadLB | kPadY, kDidntCombo = kPadLB | kPadX;
inline constexpr char kWorkedKeys[] = "LB+Y";
inline constexpr char kDidntKeys[] = "LB+X";

/// The mark a press of the strip's buttons makes: `held` the pad now, `pressed` the buttons that went down this tick. LB
/// must be held and Y or X go down (LB first, as a combo the input hook owns).
inline std::optional<testchecks::Mark> StripPress(unsigned short held, unsigned short pressed) {
    if (!(held & kPadLB)) return std::nullopt;
    if (pressed & kPadY) return testchecks::Mark::Worked;
    if (pressed & kPadX) return testchecks::Mark::Didnt;
    return std::nullopt;
}

/// Another binding owned now that uses the strip's combos (Midnight Wesker's form moves: LB+A, X, B, Y while transformed):
/// the strip's buttons wait for it to end.
inline bool StripYields(const std::vector<unsigned short>& owned) {
    for (const unsigned short combo : owned)
        if (combo == kWorkedCombo || combo == kDidntCombo) return true;
    return false;
}

/// The check the strip names now: the first one needing eyes and not yet marked in this version, of the live moments
/// (`live`, Bit() of each) in kStripOrder, in the sheet's order. -1: none.
inline int StripCheck(const testchecks::Sheet& sheet, const testchecks::Marks& marks, unsigned live) {
    for (const Moment m : kStripOrder) {
        if (!(live & Bit(m))) continue;
        for (std::size_t i = 0; i < sheet.checks.size(); ++i) {
            const testchecks::Check& c = sheet.checks[i];
            if (c.eyes && MomentFromKey(c.moment) == m &&
                testchecks::MarkOf(marks, sheet.version, c.id) == testchecks::Mark::NotTried)
                return static_cast<int>(i);
        }
    }
    return -1;
}

/// The strip's words for a check: its step ("{boss}" the arena's boss, else "The boss"), or its label when it has none.
inline std::string StepText(const testchecks::Check& c, std::string_view boss) {
    std::string text = c.step.empty() ? c.label : c.step;
    const std::string name = boss.empty() ? std::string("The boss") : std::string(boss);
    for (std::size_t at = text.find("{boss}"); at != std::string::npos; at = text.find("{boss}", at + name.size()))
        text.replace(at, 6, name);
    return text;
}

// ---- The steps just played -------------------------------------------------------------------------------------------------

/// The moments played since the shop last listed them (T5: "between arenas, the shop shows the steps just played"). The shop
/// showing them marks them shown; the next arena's start forgets the shown ones, so a "?" stop met after the shop waits for
/// the next one.
class Played {
public:
    void See(Moment m) { seen_ |= Bit(m); }
    void SeeAll(unsigned live) { seen_ |= live; }
    unsigned seen() const { return seen_; }
    void Shown() { shown_ |= seen_; }
    void NextArena() {
        seen_ &= ~shown_;
        shown_ = 0;
    }
    /// The checks needing eyes of the moments played, in the sheet's order (marked or not: the shop can change a mark).
    std::vector<int> Checks(const testchecks::Sheet& sheet) const {
        std::vector<int> out;
        for (std::size_t i = 0; i < sheet.checks.size(); ++i) {
            const testchecks::Check& c = sheet.checks[i];
            if (c.eyes && (seen_ & Bit(MomentFromKey(c.moment)))) out.push_back(static_cast<int>(i));
        }
        return out;
    }

private:
    unsigned seen_ = 0, shown_ = 0;
};

// ---- The shop's rows ---------------------------------------------------------------------------------------------------

/// A step the shop lists: two rows, WORKED and DIDN'T, each one press (the online shop's X and Y are its RESTOCK and
/// ORGANIZE, and LB and RB jump between its tabs, so A on a row is the one press left).
struct ShopRow {
    std::string id;    // the check's
    std::string step;  // StepText's
    std::string text;  // the check's full words (the row's help)
    testchecks::Mark mark = testchecks::Mark::NotTried;
    bool operator==(const ShopRow& o) const { return id == o.id && step == o.step && text == o.text && mark == o.mark; }
};
inline constexpr char kShopCategory[] = "TESTS";
inline constexpr char kShopKey[] = "guide/";

inline std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    return s;
}

/// The shop's two rows for a step.
inline std::array<nativemenu::Item, 2> ShopItems(const ShopRow& r) {
    std::array<nativemenu::Item, 2> items;
    for (int k = 0; k < 2; ++k) {
        const bool worked = k == 0;
        const testchecks::Mark mine = worked ? testchecks::Mark::Worked : testchecks::Mark::Didnt;
        nativemenu::Item& item = items[static_cast<std::size_t>(k)];
        item.label = std::string(worked ? "WORKED: " : "DIDN'T: ") + Upper(r.step);
        item.help = r.text + (r.text.empty() ? "" : "\n") + (worked ? "A: mark it WORKED." : "A: mark it DIDN'T.") +
                    " Your marks go with your next logs.";
        item.icon = worked ? "star" : "skull";
        item.key = std::string(kShopKey) + r.id + (worked ? "/worked" : "/didnt");
        item.detail = r.mark == mine ? "MARKED" : "";
        item.category = kShopCategory;
    }
    return items;
}

/// The online shop's model with the steps just played after its own rows (T5 "ingame"). It wraps the online stage's model
/// (online_stage_ui_host.inc): every other screen and every row of the shop's own goes to it unchanged. The game thread
/// offers the rows and takes the marks made; the menu's thread builds and decides (both under this lock).
class ShopTests final : public nativemenu::Model {
public:
    void Wrap(nativemenu::Model* inner) {
        std::lock_guard lock(mutex_);
        inner_ = inner;
    }
    bool Wraps(const nativemenu::Model* inner) const {
        std::lock_guard lock(mutex_);
        return inner_ != nullptr && inner_ == inner;
    }
    /// The rows to list at the shop's next build (none: the shop as it is). True when they changed.
    bool Offer(std::vector<ShopRow> rows) {
        std::lock_guard lock(mutex_);
        if (rows == offered_) return false;
        offered_ = std::move(rows);
        return true;
    }
    /// The marks chosen in the shop since the last call, in order.
    std::vector<std::pair<std::string, testchecks::Mark>> TakeChosen() {
        std::lock_guard lock(mutex_);
        return std::exchange(chosen_, {});
    }
    /// True once after a shop's build listed the rows (the game thread then counts them shown).
    bool TakeShown() {
        std::lock_guard lock(mutex_);
        return std::exchange(shownFlag_, false);
    }

    nativemenu::Screen Build(nativemenu::ScreenId id) override {
        nativemenu::Model* inner = Inner();
        if (!inner) return {};
        nativemenu::Screen screen = inner->Build(id);
        Add(screen);
        return screen;
    }
    nativemenu::Screen BuildFor(nativemenu::ScreenId id, int seat) override {
        nativemenu::Model* inner = Inner();
        if (!inner) return {};
        nativemenu::Screen screen = inner->BuildFor(id, seat);
        Add(screen);
        return screen;
    }
    nativemenu::Decision Decide(nativemenu::ScreenId id, int index) override {
        if (auto d = Mine(index)) return *d;
        nativemenu::Model* inner = Inner();
        return inner ? inner->Decide(id, index) : nativemenu::Decision{};
    }
    nativemenu::Decision DecideFor(nativemenu::ScreenId id, int index, int seat) override {
        if (auto d = Mine(index)) return *d;
        nativemenu::Model* inner = Inner();
        return inner ? inner->DecideFor(id, index, seat) : nativemenu::Decision{};
    }
    nativemenu::Decision Press(nativemenu::ScreenId id, const std::string& button, int index) override {
        nativemenu::Model* inner = Inner();
        if (!inner) return {};
        {
            std::lock_guard lock(mutex_);
            if (!listed_.empty() && index >= built_) return {};  // the cursor on a row of ours: nothing of the shop's
        }
        return inner->Press(id, button, index);
    }
    int SplitSeats() override {
        nativemenu::Model* inner = Inner();
        return inner ? inner->SplitSeats() : 1;
    }
    nativemenu::ScreenId SeatScreen(int seat, nativemenu::ScreenId current) override {
        nativemenu::Model* inner = Inner();
        return inner ? inner->SeatScreen(seat, current) : current;
    }

    /// The online shop's screen (Shop B: its panel, its header "SHOP ...").
    static bool IsShop(const nativemenu::Screen& screen) {
        return screen.panel == nativemenu::Panel::Shop && screen.header.rfind("SHOP", 0) == 0;
    }

private:
    nativemenu::Model* Inner() const {
        std::lock_guard lock(mutex_);
        return inner_;
    }
    void Add(nativemenu::Screen& screen) {
        std::lock_guard lock(mutex_);
        built_ = static_cast<int>(screen.items.size());
        listed_.clear();
        if (!IsShop(screen) || offered_.empty()) return;
        listed_ = offered_;
        for (const ShopRow& r : listed_)
            for (nativemenu::Item& item : ShopItems(r)) screen.items.push_back(std::move(item));
        shownFlag_ = true;
    }
    std::optional<nativemenu::Decision> Mine(int index) {
        std::lock_guard lock(mutex_);
        if (listed_.empty() || index < built_ || index >= built_ + 2 * static_cast<int>(listed_.size())) return std::nullopt;
        const auto row = static_cast<std::size_t>((index - built_) / 2);
        const bool worked = (index - built_) % 2 == 0;
        const testchecks::Mark mark = worked ? testchecks::Mark::Worked : testchecks::Mark::Didnt;
        ShopRow& r = listed_[row];
        r.mark = mark;
        for (ShopRow& o : offered_)
            if (o.id == r.id) o.mark = mark;
        chosen_.emplace_back(r.id, mark);
        nativemenu::Decision d;
        d.outcome = nativemenu::Outcome::Refresh;
        d.focus = std::string(kShopKey) + r.id + (worked ? "/worked" : "/didnt");
        return d;
    }

    mutable std::mutex mutex_;
    nativemenu::Model* inner_ = nullptr;
    std::vector<ShopRow> offered_, listed_;
    int built_ = 0;  // the inner screen's rows at the last build: ours come after them
    std::vector<std::pair<std::string, testchecks::Mark>> chosen_;
    bool shownFlag_ = false;
};

// ---- stops-online#5: the stop a continued run meets again --------------------------------------------------------------

/// A stop left before it settled (its vote under way when the players quit) must come back the same once CONTINUE ONLINE RUN
/// goes on with that run: the same stop, the same number of choices. `session` tells one session's views from the next (the
/// match's generation), `run` the online run (its first arena's epoch), `resumed` a session that continued a saved run.
class StopRecall {
public:
    struct Verdict {
        bool pass = false;
        int index = 0, choices = 0, wasIndex = 0, wasChoices = 0;
    };

    /// Each intermission view on this machine. A verdict once, at the first stop a resumed session of the same run meets.
    std::optional<Verdict> See(int session, std::uint64_t run, bool resumed, bool atStop, int index, int choices, bool settled,
                               bool travelling) {
        if (open_.index > 0 && session != open_.session) {
            // A later session: the stop left open is the one to meet.
            if (resumed && (open_.run == 0 || run == 0 || open_.run == run)) {
                if (atStop && index > 0) {
                    Verdict v{index == open_.index && choices == open_.choices, index, choices, open_.index, open_.choices};
                    open_ = {};
                    return v;
                }
                if (travelling) open_ = {};  // the continued run went another way: nothing to compare
                return std::nullopt;
            }
            if (!resumed && (atStop || travelling)) open_ = {};  // a new run, not the saved one
        }
        if (session == open_.session && open_.index > 0 && (settled || !atStop)) open_ = {};  // it settled here
        if (atStop && index > 0 && !settled) open_ = {session, run, index, choices};
        return std::nullopt;
    }
    int OpenIndex() const { return open_.index; }

private:
    struct Open {
        int session = -1;
        std::uint64_t run = 0;
        int index = 0, choices = 0;
    };
    Open open_;
};

}  // namespace rmre5::testguide
