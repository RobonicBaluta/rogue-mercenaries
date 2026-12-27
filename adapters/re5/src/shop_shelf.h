#pragma once

// The main menu SHOP's shelf from what it lists (nativemenu::ShopShelf; the user's Shop Rework answers, 2026-12-12,
// https://claude.ai/artifact/RPmTYhFtrwWwStV427UU3G): five tabs, each with how many of it the player owns; the tab's filters
// (LT and RT: perks by slot or by character, guns by kind, season items by kind); its squares in the order the user picked
// ("what you can afford, cheapest first; then too dear; then owned"); the PERKS tab with the character played first, then
// everyone's, then the other characters' dimmed, each with its face ("Yours first, then the rest"); a chip on each square
// (EQUIPPED, NEW, OWNED). The caller gives each thing's row and data (its line, bars, numbers, A's word) and the strip.

#include <algorithm>
#include <climits>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "native_menu.h"

namespace rmre5::shopshelf {

inline constexpr const char* kGuns = "GUNS";
inline constexpr const char* kPerks = "PERKS";
inline constexpr const char* kMusic = "MUSIC";
inline constexpr const char* kVoices = "VOICES";  // the Merchant's and the announcer's packs (voice_out.h, 2026-12-20)
inline constexpr const char* kSeason = "SEASON";
inline constexpr const char* kWardrobe = "WARDROBE";
inline constexpr const char* kAll = "ALL";
inline constexpr const char* kCharFilter = "char:";  // a character's filter: "char:<id>"

// One thing the SHOP lists.
struct Good {
    nativemenu::Item item;           // its row: key, name, help, icon or picture, colour
    std::string tab;                 // the tab it is in
    std::string kind;                // the filter it is under ("HANDGUNS", "STYLE", "PLATES"; "" ALL alone)
    std::string character;           // a perk's character ("" everyone's)
    std::string band;                // its section inside its filter (the WARDROBE's BACKGROUNDS: "BANNERS", "PLATES"; "" none)
    bool filterOnly = false;         // shown under its filter alone, not under ALL (a band's NO BANNER YET)
    std::int64_t price = -1;         // for sale: its price (-1 not for sale: owned, a contract)
    bool bounty = false;             // priced in BOUNTY (else Credits)
    bool owned = false, equipped = false, fresh = false;
    bool info = false;               // a contract or a note: first in its tab, under ALL alone, not counted
    bool soon = false;               // on sale later (a drop's FROM): listed with the ones too dear
    bool counted = true;             // in its tab's count (a crate, bought again and again: not)
    nativemenu::ShopShelf::Square square;  // its data; the shelf adds its chip, afford, dim and section
    int source = -1;                 // the caller's own index (the season parts' row)
};

struct Character {
    std::string id, name;  // "chris", "CHRIS REDFIELD"
    std::string chip;      // the filter's word ("CHRIS")
    int portrait = -1;
};

struct Inputs {
    std::vector<Good> goods;
    std::vector<std::string> tabs;       // shown, in order
    std::string tab;                     // the tab wanted (none: the first)
    std::string filter;                  // the filter wanted: "ALL", a kind, "char:<id>" (none or gone: ALL)
    std::vector<std::string> kindOrder;  // the filters' order (kinds not in it follow, as they first come)
    std::vector<std::string> bandOrder;  // a filter's bands' order (Good::band; bands not in it follow, as they first come)
    std::string me;                      // the character played ("" none chosen)
    std::vector<Character> characters;   // CHARACTERS' order: the perks' faces and filters
    std::int64_t credits = 0;
    std::int64_t bounty = -1;            // -1 not known
    // The squares' keys in the order to keep (this tab and filter's first sort, so nothing jumps after a buy: the bought one
    // flips over where it was); keys not in it follow, in the usual order. Empty: the usual order.
    std::vector<std::string> order;
};

struct Result {
    nativemenu::ShopShelf shelf;           // its tabs, filters and squares (the strip is the caller's)
    std::vector<nativemenu::Item> items;   // the squares' rows, in order
    std::vector<int> goods;                // by square: its good
    std::vector<std::string> filterIds;    // by filter: "ALL", the kind, "char:<id>"
    std::string tab, filter;               // the tab and filter shown
};

namespace detail {

inline const Character* FindCharacter(const std::vector<Character>& all, const std::string& id) {
    for (const Character& c : all) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

// The order the user picked: what can be bought now (cheapest first), then what is too dear or not on sale yet (cheapest
// first), then what is owned (as listed).
inline int Group(const Good& g, bool afford) {
    if (g.owned || g.price < 0) return 2;
    return afford && !g.soon ? 0 : 1;
}

}  // namespace detail

inline bool Affords(const Good& g, std::int64_t credits, std::int64_t bounty) {
    if (g.price < 0) return true;
    const std::int64_t money = g.bounty ? bounty : credits;
    return money >= 0 && g.price <= money;
}

inline Result Build(const Inputs& in) {
    Result out;
    // The tabs, with how many of each the player owns (the WARDROBE is all theirs: no count).
    for (const std::string& name : in.tabs) {
        nativemenu::ShopShelf::Tab tab;
        tab.name = name;
        for (const Good& g : in.goods) {
            if (g.tab != name) continue;
            tab.fresh = tab.fresh || g.fresh;
            if (g.info || !g.counted || name == kWardrobe) continue;
            ++tab.total;
            if (g.owned) ++tab.owned;
        }
        out.shelf.tabs.push_back(std::move(tab));
    }
    int tab = 0;
    for (int i = 0; i < static_cast<int>(in.tabs.size()); ++i) {
        if (in.tabs[static_cast<std::size_t>(i)] == in.tab) tab = i;
    }
    out.shelf.tab = tab;
    out.tab = in.tabs.empty() ? std::string() : in.tabs[static_cast<std::size_t>(tab)];

    // Its filters: ALL, its kinds in kindOrder's order (then the rest as they come), then on PERKS a face for each character
    // with perks of their own.
    std::vector<std::string> kinds;
    for (const std::string& k : in.kindOrder) {
        for (const Good& g : in.goods) {
            if (g.tab == out.tab && !g.info && g.kind == k) {
                kinds.push_back(k);
                break;
            }
        }
    }
    for (const Good& g : in.goods) {
        if (g.tab == out.tab && !g.info && !g.kind.empty() && std::find(kinds.begin(), kinds.end(), g.kind) == kinds.end())
            kinds.push_back(g.kind);
    }
    std::vector<const Character*> faces;
    if (out.tab == kPerks) {
        for (const Character& c : in.characters) {
            for (const Good& g : in.goods) {
                if (g.tab == out.tab && g.character == c.id) {
                    faces.push_back(&c);
                    break;
                }
            }
        }
    }
    if (kinds.size() + faces.size() > 1) {
        out.shelf.filters.push_back({kAll, -1});
        out.filterIds.push_back(kAll);
        for (const std::string& k : kinds) {
            out.shelf.filters.push_back({k, -1});
            out.filterIds.push_back(k);
        }
        for (const Character* c : faces) {
            out.shelf.filters.push_back({c->chip, c->portrait});
            out.filterIds.push_back(kCharFilter + c->id);
        }
    }
    int filter = 0;
    for (int i = 0; i < static_cast<int>(out.filterIds.size()); ++i) {
        if (out.filterIds[static_cast<std::size_t>(i)] == in.filter) filter = i;
    }
    out.shelf.filter = filter;
    out.filter = out.filterIds.empty() ? std::string(kAll) : out.filterIds[static_cast<std::size_t>(filter)];
    const bool all = out.filter == kAll;
    // One kind alone has no filter row: its goods are shown as its filter would show them (its bands, NO BANNER YET).
    const bool lone = out.filterIds.empty() && kinds.size() == 1 && faces.empty();
    const bool byCharacter = out.filter.rfind(kCharFilter, 0) == 0;
    const std::string who = byCharacter ? out.filter.substr(std::string(kCharFilter).size()) : std::string();

    // The goods shown, in sections: the PERKS tab's character played, everyone's, the other characters'; the SEASON tab's
    // contracts, then what is on sale; any other tab one section.
    struct Section {
        std::string title;
        int face = -1;
        bool dim = false;
        std::vector<int> goods;
    };
    std::vector<Section> sections;
    const auto shown = [&](const Good& g) {
        if (g.tab != out.tab) return false;
        if (g.info) return all;
        if (all) return !g.filterOnly || lone;
        if (byCharacter) return (g.character == who || g.character.empty()) && !g.filterOnly;  // theirs, and everyone's
        return g.kind == out.filter;
    };
    if (out.tab == kPerks) {
        const Character* me = in.me.empty() ? nullptr : detail::FindCharacter(in.characters, in.me);
        if (byCharacter) {
            // A character's filter: their own perks (dimmed when they are not the one played), then everyone's.
            const Character* c = detail::FindCharacter(in.characters, who);
            const std::string name = c != nullptr ? c->name : who;
            sections.push_back({who == in.me ? name + ", WHO YOU PLAY" : name, c != nullptr ? c->portrait : -1, !in.me.empty() && who != in.me, {}});
            sections.push_back({"EVERYONE'S", -1, false, {}});
        } else {
            sections.push_back({me != nullptr ? me->name + ", WHO YOU PLAY" : std::string(), me != nullptr ? me->portrait : -1, false, {}});
            sections.push_back({"EVERYONE'S", -1, false, {}});
            sections.push_back({"OTHER CHARACTERS'", -1, !in.me.empty(), {}});
        }
        for (int i = 0; i < static_cast<int>(in.goods.size()); ++i) {
            const Good& g = in.goods[static_cast<std::size_t>(i)];
            if (!shown(g)) continue;
            if (byCharacter) sections[g.character.empty() ? 1 : 0].goods.push_back(i);
            else if (!g.character.empty() && g.character == in.me) sections[0].goods.push_back(i);
            else if (g.character.empty()) sections[1].goods.push_back(i);
            else sections[2].goods.push_back(i);
        }
        // Nobody chosen yet: no section of their own, and the others' are not "other".
        if (!byCharacter && me == nullptr) sections[2].title = "EACH CHARACTER'S";
    } else {
        Section info{"", -1, false, {}}, rest{"", -1, false, {}};
        for (int i = 0; i < static_cast<int>(in.goods.size()); ++i) {
            const Good& g = in.goods[static_cast<std::size_t>(i)];
            if (!shown(g)) continue;
            (g.info ? info : rest).goods.push_back(i);
        }
        if (out.tab == kSeason && !info.goods.empty() && !rest.goods.empty()) {
            info.title = "THIS WEEK'S CONTRACTS";
            rest.title = "ON SALE";
        }
        // A filter whose goods have bands (the WARDROBE's BACKGROUNDS: BANNERS, then PLATES): a section each, in bandOrder.
        const bool banded = (!all || lone) && !byCharacter && std::any_of(rest.goods.begin(), rest.goods.end(), [&](int i) {
            return !in.goods[static_cast<std::size_t>(i)].band.empty();
        });
        sections.push_back(std::move(info));
        if (!banded) {
            sections.push_back(std::move(rest));
        } else {
            std::vector<std::string> bands;
            for (const std::string& b : in.bandOrder) {
                for (const int i : rest.goods) {
                    if (in.goods[static_cast<std::size_t>(i)].band == b) {
                        bands.push_back(b);
                        break;
                    }
                }
            }
            for (const int i : rest.goods) {
                const std::string& b = in.goods[static_cast<std::size_t>(i)].band;
                if (std::find(bands.begin(), bands.end(), b) == bands.end()) bands.push_back(b);
            }
            for (const std::string& b : bands) {
                Section band{b, -1, false, {}};
                for (const int i : rest.goods) {
                    if (in.goods[static_cast<std::size_t>(i)].band == b) band.goods.push_back(i);
                }
                sections.push_back(std::move(band));
            }
        }
    }

    std::map<std::string, int> rank;
    for (int i = 0; i < static_cast<int>(in.order.size()); ++i) rank.emplace(in.order[static_cast<std::size_t>(i)], i);
    const auto rankOf = [&](const Good& g) {
        const auto it = rank.find(g.item.key);
        return it == rank.end() ? INT_MAX : it->second;
    };
    for (Section& section : sections) {
        // Contracts and notes first, as they come; then the order kept; then the user's order.
        std::stable_sort(section.goods.begin(), section.goods.end(), [&](int a, int b) {
            const Good& x = in.goods[static_cast<std::size_t>(a)];
            const Good& y = in.goods[static_cast<std::size_t>(b)];
            if (x.info != y.info) return x.info;
            if (x.info) return false;
            if (const int rx = rankOf(x), ry = rankOf(y); rx != ry) return rx < ry;
            const int gx = detail::Group(x, Affords(x, in.credits, in.bounty)), gy = detail::Group(y, Affords(y, in.credits, in.bounty));
            if (gx != gy) return gx < gy;
            if (gx < 2 && x.price != y.price) return x.price < y.price;
            return false;
        });
        bool first = true;
        for (const int i : section.goods) {
            const Good& g = in.goods[static_cast<std::size_t>(i)];
            nativemenu::ShopShelf::Square sq = g.square;
            sq.afford = Affords(g, in.credits, in.bounty) && !g.soon;
            sq.dim = section.dim || g.filterOnly;  // a band's note (NO BANNER YET) faded
            if (sq.chip.empty()) sq.chip = g.equipped ? "EQUIPPED" : g.fresh ? "NEW" : g.owned ? "OWNED" : "";
            if (sq.face < 0 && out.tab == kPerks && !g.character.empty() && !(byCharacter || g.character == in.me)) {
                if (const Character* c = detail::FindCharacter(in.characters, g.character)) sq.face = c->portrait;
            }
            if (first && !section.title.empty()) {
                sq.section = section.title;
                sq.sectionFace = section.face;
            }
            first = false;
            out.shelf.squares.push_back(std::move(sq));
            nativemenu::Item item = g.item;
            item.category = out.tab;
            out.items.push_back(std::move(item));
            out.goods.push_back(i);
        }
    }
    if (out.shelf.squares.empty()) {
        out.shelf.empty = all ? "Nothing in this tab yet." : "Nothing under this filter: LT and RT change it.";
    }
    return out;
}

// The filter `by` steps from the one shown (LT -1, RT +1), going round; its id.
inline std::string StepFilter(const Result& r, int by) {
    const int n = static_cast<int>(r.filterIds.size());
    if (n == 0) return kAll;
    const int at = ((r.shelf.filter + by) % n + n) % n;
    return r.filterIds[static_cast<std::size_t>(at)];
}

// The tab `by` steps from the one shown (LB -1, RB +1), going round; its name.
inline std::string StepTab(const Inputs& in, const Result& r, int by) {
    const int n = static_cast<int>(in.tabs.size());
    if (n == 0) return {};
    const int at = ((r.shelf.tab + by) % n + n) % n;
    return in.tabs[static_cast<std::size_t>(at)];
}

}  // namespace rmre5::shopshelf
