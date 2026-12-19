#pragma once

// Enhanced Movement beside Project Bingo (desk enhanced-movement-doesn-t-work-with-bing; the user, 2026-12-19: "Enhanced
// movement doesn't work with bingo project, something we can do?"). Both mods turn the same three calls of the game's code
// to functions of their own, and each one checks the call's five bytes are the game's before it writes (verified-static
// 2026-12-19: Enhanced Movement 3.5 and 4.0, Project Bingo V2 and V3; research/re5-engine-map.md "Project Bingo"):
//
//   0x007DC758, 0x007DE1CF   two calls of the game's 0x007D6C80, the action prompts' message lookup: Bingo's
//                            _gigante_prompt_message (its El Gigante prompts, messages 0xFB..0xFE) and Enhanced Movement's
//   0x00842911               the player camera's call of its update, 0x00837D30: Bingo's update_mount_view (the camera
//                            on El Gigante's back) and Enhanced Movement's camera
//
// Bingo patches about 3 s after the game starts, Enhanced Movement checks about 6.5 s after: it found Bingo's calls and
// turned itself off (tester taroataro, 0.3.9g, 2026-12-19: RUNNING in starts without Bingo V3, TURNED ITSELF OFF in every
// start with it). Bingo going second would lose its prompts and its camera the same way. Each replacement ends in the
// game's function (Bingo's through an `add eax, <the game's offset>`, bingo_versions.h's reaches), so the two can be put
// one after the other: the game's call goes to Bingo's, Bingo's on to Enhanced Movement's, that one to the game's.
//
// What em_bingo_chain.cpp does with this, from the game's start, for a Bingo version whose reaches are known (any other is
// left alone: the two mods as they would be without this, Enhanced Movement off when Bingo patched first):
//   1. until Enhanced Movement has checked (its log says it hooked or turned itself off; RE5 Photo Mode too when it runs: it
//      checks the camera's call), a call Bingo has turned to its own is given back to the game's function (Bingo's is
//      remembered), so their checks see the game's bytes;
//   2. then, for each function, from what its calls hold at that moment (Enhanced Movement takes back what it wrote when a
//      later step of its fails): when Enhanced Movement holds its calls and Bingo had them too, Bingo's reaches go to
//      Enhanced Movement's function and the calls back to Bingo's (the chain); else Bingo gets back the calls Enhanced
//      Movement does not hold, and Enhanced Movement keeps the rest (two different functions of Enhanced Movement's for one
//      of the game's, Bingo's reaches not written); Enhanced Movement off: Bingo gets all of its calls back;
//   3. when Enhanced Movement checked first and Bingo has not patched yet, its calls are given back to the game's function
//      for a while (kBingoWaitMs), so Bingo's own check passes, and then chained the same way.
// A call that holds anything else (a third mod's, or the game's code not unpacked yet when it is all over) is never written.
//
// No Windows and no game memory here: the tests run it.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace rmre5::embingo {

/// One of the game's calls both mods turn to their own function.
struct Site {
    std::uintptr_t at;      // the call (E8 and its 32-bit distance)
    std::uintptr_t callee;  // the game's function it calls
    const char* what;
};

inline constexpr Site kSites[] = {
    {0x007DC758, 0x007D6C80, "an action prompt's message"},
    {0x007DE1CF, 0x007D6C80, "an action prompt's message (its second call)"},
    {0x00842911, 0x00837D30, "the player camera's update"},
};
inline constexpr std::size_t kSiteCount = std::size(kSites);

inline constexpr std::uint8_t kCallOpcode = 0xE8;
/// How long Bingo has to patch the calls given back to the game's function for it, after Enhanced Movement checked first.
inline constexpr std::uint32_t kBingoWaitMs = 20000;
/// After this the watch stops waiting for Enhanced Movement's word (it gives up itself 120 s after its start).
inline constexpr std::uint32_t kEmLimitMs = 125000;

/// A module's place in memory.
struct Range {
    std::uintptr_t lo = 0;
    std::uintptr_t hi = 0;
    bool Has(std::uintptr_t a) const { return a >= lo && a < hi; }
};

/// The call's 32-bit distance from `site` to `target`, and back (wrapping as the CPU does).
inline std::uint32_t RelTo(std::uintptr_t site, std::uintptr_t target) {
    return static_cast<std::uint32_t>(static_cast<std::uint32_t>(target) - static_cast<std::uint32_t>(site + 5));
}
inline std::uintptr_t TargetOf(std::uintptr_t site, std::uint32_t rel) {
    return static_cast<std::uintptr_t>(static_cast<std::uint32_t>(static_cast<std::uint32_t>(site + 5) + rel));
}

enum class Holder {
    Game,   // the game's own call
    Bingo,  // a call into Project Bingo's module
    Em,     // a call into Enhanced Movement's
    Other,  // anything else: not unpacked yet, a third mod's call, no call
};

/// What one of the calls holds now.
struct Seen {
    Holder holder = Holder::Other;
    std::uint32_t rel = 0;      // its 32-bit distance as read (a write expects to find it)
    std::uintptr_t target = 0;  // where it calls (0: no call)
};

inline Seen Classify(const Site& s, std::uint8_t opcode, std::uint32_t rel, Range bingo, Range em) {
    Seen seen;
    seen.rel = rel;
    if (opcode != kCallOpcode) return seen;
    seen.target = TargetOf(s.at, rel);
    if (seen.target == s.callee) seen.holder = Holder::Game;
    else if (bingo.Has(seen.target)) seen.holder = Holder::Bingo;
    else if (em.Has(seen.target)) seen.holder = Holder::Em;
    return seen;
}

/// Change one call's distance from `from` to `to` (only if it still holds `from`).
struct SiteWrite {
    std::size_t site;
    std::uint32_t from;
    std::uint32_t to;
    bool toBingoInChain;  // it hands the call to Bingo's function whose reaches go to Enhanced Movement's
};

/// What one look asks (the calls; Bingo's reaches are written during the look, by PointReaches), and what to log.
struct Plan {
    std::vector<SiteWrite> sites;
    std::vector<std::string> notes;
};

/// What Enhanced Movement's log says.
enum class EmWord {
    Checking,  // nothing yet
    Checked,   // its hooks are installed (or kEmLimitMs went by without a word: the calls as they are)
    Off,       // it turned itself off: what it wrote it took back (or should have)
};

/// Points all of Bingo's reaches of the game's function `callee` at `to`, or none (false: none; em_bingo_chain.cpp takes
/// back the ones it wrote when one fails).
using PointReaches = std::function<bool(std::uintptr_t callee, std::uintptr_t to)>;

enum class Stage {
    HoldForEm,     // Enhanced Movement has not checked yet: Bingo's calls are given back to the game's function
    HoldForBingo,  // Enhanced Movement checked first: its calls given back to the game's function until Bingo has patched
    Watch,         // settled: what was written is watched, and left alone once another mod changes it
};

inline const char* HolderName(Holder h) {
    switch (h) {
        case Holder::Game: return "the game's";
        case Holder::Bingo: return "Project Bingo's";
        case Holder::Em: return "Enhanced Movement's";
        default: return "another";
    }
}

inline std::string Hex(std::uintptr_t v) {
    static const char* digits = "0123456789ABCDEF";
    std::string out(8, '0');
    for (int i = 7; i >= 0; --i, v >>= 4) out[static_cast<std::size_t>(i)] = digits[v & 0xF];
    return out;
}

class Arbiter {
public:
    /// `chainable`: Bingo's version is known and each of its reaches holds what its row says (em_bingo_chain.cpp checks).
    /// Not chainable: hands off, nothing is ever written (the two mods as they would be without this).
    explicit Arbiter(bool chainable) : chainable_(chainable) {}

    /// One look at the calls. `em`: what Enhanced Movement's log says (Checking until it has checked); `ms`: since the watch
    /// started; `pointReaches`: called when a function is chained, before the plan's calls are written.
    Plan Step(const Seen (&now)[kSiteCount], EmWord em, std::uint32_t ms, const PointReaches& pointReaches) {
        Plan p;
        if (!chainable_) {
            if (stage_ != Stage::Watch) {
                stage_ = Stage::Watch;
                p.notes.push_back("Project Bingo's calls of the game's are not known for this version: the calls are left as the "
                                  "two mods put them (Enhanced Movement turns itself off when Project Bingo patched first)");
            }
            return p;
        }
        for (std::size_t i = 0; i < kSiteCount; ++i) {
            if (now[i].holder == Holder::Bingo) {
                if (bingo_[i] == 0) bingoSeen_ = true;
                bingo_[i] = now[i].target;
            }
        }
        switch (stage_) {
            case Stage::HoldForEm:
                // What it holds now, not what it once wrote: it takes its calls back when a later step of its fails.
                for (std::size_t i = 0; i < kSiteCount; ++i) em_[i] = now[i].holder == Holder::Em ? now[i].target : 0;
                if (em != EmWord::Checking) {  // what each call holds now is the start of the last step (one write per call)
                    Settle(p, now, ms, em == EmWord::Off, pointReaches);
                    break;
                }
                for (std::size_t i = 0; i < kSiteCount; ++i) {
                    if (now[i].holder != Holder::Bingo) continue;
                    p.sites.push_back({i, now[i].rel, RelTo(kSites[i].at, kSites[i].callee), false});
                    p.notes.push_back("Project Bingo turned " + Hex(kSites[i].at) + " (" + kSites[i].what + ") to its " +
                                      Hex(now[i].target) + ": the game's call goes back until Enhanced Movement has checked");
                }
                break;
            case Stage::HoldForBingo: {
                bool all = true;
                for (std::size_t i = 0; i < kSiteCount; ++i) {
                    if (heldForBingo_[i] && bingo_[i] == 0) all = false;
                }
                if (all || ms >= holdUntil_) {
                    p.notes.push_back(all ? "Project Bingo patched the calls given back to it"
                                          : "Project Bingo did not patch them in " + std::to_string(kBingoWaitMs / 1000) +
                                                " s (it had checked before): Enhanced Movement keeps them");
                    Final(p, now, pointReaches);
                }
                break;
            }
            case Stage::Watch:
                for (std::size_t i = 0; i < kSiteCount; ++i) {
                    if (!managed_[i] || now[i].rel == wrote_[i]) continue;
                    managed_[i] = false;
                    p.notes.push_back(Hex(kSites[i].at) + " (" + kSites[i].what + ") was changed after: it calls " +
                                      HolderName(now[i].holder) + " " + Hex(now[i].target) + " now, left as it is");
                }
                break;
        }
        return p;
    }

    Stage stage() const { return stage_; }
    /// The calls chained (the game's -> Bingo's -> Enhanced Movement's -> the game's), set when settled.
    int chained() const { return chained_; }

private:
    void Settle(Plan& p, const Seen (&now)[kSiteCount], std::uint32_t ms, bool emOff, const PointReaches& pointReaches) {
        if (emOff) {
            off_ = true;
            for (std::uintptr_t& fn : em_) fn = 0;  // a call it left behind is not its hook any more
            p.notes.push_back("Enhanced Movement turned itself off: Project Bingo gets back the calls it had");
        }
        // Enhanced Movement checked before Bingo patched anything: its calls go back to the game's for Bingo's check (it
        // patches all of them in one go, so one seen means it has had its go).
        bool any = false;
        if (!off_ && !bingoSeen_) {
            for (std::size_t i = 0; i < kSiteCount; ++i) {
                if (now[i].holder != Holder::Em) continue;
                heldForBingo_[i] = true;
                any = true;
                p.sites.push_back({i, now[i].rel, RelTo(kSites[i].at, kSites[i].callee), false});
            }
        }
        if (any) {
            holdUntil_ = ms + kBingoWaitMs;
            stage_ = Stage::HoldForBingo;
            p.notes.push_back("Enhanced Movement hooked before Project Bingo patched: its calls go back to the game's for up to " +
                              std::to_string(kBingoWaitMs / 1000) + " s, for Project Bingo's check");
            return;
        }
        Final(p, now, pointReaches);
    }

    // Each of the game's functions with its calls: chained, or each call to the one mod that can have it.
    void Final(Plan& p, const Seen (&now)[kSiteCount], const PointReaches& pointReaches) {
        for (std::size_t i = 0; i < kSiteCount; ++i) {
            if (now[i].holder == Holder::Other) foreign_[i] = true;  // a third mod's (or nothing to tell): never written
        }
        std::vector<std::uintptr_t> callees;
        for (const Site& s : kSites) {
            bool listed = false;
            for (std::uintptr_t c : callees) listed = listed || c == s.callee;
            if (!listed) callees.push_back(s.callee);
        }
        for (std::uintptr_t callee : callees) {
            // The chain wants every call of this function Bingo had to be Enhanced Movement's too, all to one function of it.
            std::uintptr_t emFn = 0;
            bool same = true, bingoAny = false;
            for (std::size_t i = 0; i < kSiteCount; ++i) {
                if (kSites[i].callee != callee || foreign_[i]) continue;
                if (em_[i] != 0) {
                    if (emFn == 0) emFn = em_[i];
                    else same = same && emFn == em_[i];
                }
                if (bingo_[i] != 0) {
                    bingoAny = true;
                    same = same && em_[i] != 0;
                }
            }
            bool chain = emFn != 0 && same && bingoAny;
            if (chain && !pointReaches(callee, emFn)) {
                chain = false;
                p.notes.push_back("the game's " + Hex(callee) + ": not chained (Project Bingo's reaches of it could not be written)");
            } else if (!chain && emFn != 0 && bingoAny) {
                p.notes.push_back("the game's " + Hex(callee) +
                                  ": not chained (Enhanced Movement's calls of it differ, or it does not hold every one Project "
                                  "Bingo had)");
            }
            for (std::size_t i = 0; i < kSiteCount; ++i) {
                if (kSites[i].callee != callee || foreign_[i]) continue;
                std::uintptr_t want = now[i].target;  // neither mod's to give: as it is
                if (bingo_[i] != 0 && (chain || em_[i] == 0)) want = bingo_[i];
                else if (em_[i] != 0) want = em_[i];
                const std::uint32_t rel = RelTo(kSites[i].at, want);
                const bool toChain = chain && want == bingo_[i];
                if (rel != now[i].rel) p.sites.push_back({i, now[i].rel, rel, toChain});
                managed_[i] = true;
                wrote_[i] = rel;
                if (toChain) ++chained_;
                std::string what;
                if (toChain) {
                    what = "the game -> Project Bingo " + Hex(bingo_[i]) + " -> Enhanced Movement " + Hex(emFn) + " -> the game's " +
                           Hex(callee);
                } else if (bingo_[i] != 0 && want == bingo_[i]) {
                    what = "Project Bingo's " + Hex(want) +
                           (off_ ? " (Enhanced Movement is off)" : " (Enhanced Movement does not hold it)");
                } else if (em_[i] != 0 && want == em_[i]) {
                    what = "Enhanced Movement's " + Hex(want) +
                           (bingo_[i] != 0 ? " (Project Bingo's left out: not chained)" : " (Project Bingo did not change it)");
                } else {
                    what = std::string(HolderName(now[i].holder)) + " " + Hex(want) + ", as it is";
                }
                p.notes.push_back(Hex(kSites[i].at) + " (" + kSites[i].what + "): " + what);
            }
        }
        stage_ = Stage::Watch;
    }

    bool chainable_;
    Stage stage_ = Stage::HoldForEm;
    bool off_ = false;  // Enhanced Movement turned itself off
    bool bingoSeen_ = false;
    std::uintptr_t bingo_[kSiteCount] = {};  // Bingo's function at each call, as last seen (0: never)
    std::uintptr_t em_[kSiteCount] = {};     // Enhanced Movement's at each call when it checked (kept while Bingo is waited for)
    bool heldForBingo_[kSiteCount] = {};
    bool foreign_[kSiteCount] = {};
    bool managed_[kSiteCount] = {};
    std::uint32_t wrote_[kSiteCount] = {};
    std::uint32_t holdUntil_ = 0;
    int chained_ = 0;
};

/// em_bingo_chain.cpp: the watch's thread, started with the mod (it ends at once unless both mods run).
void StartWatch();

}  // namespace rmre5::embingo
