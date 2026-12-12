#pragma once

// A name as the Season Shop dresses it (desk card online-shop; the user's answers on the Season Shop and VIP workshop,
// 2026-12-10): the plate behind it, its colour and glow, the badge before it, the title under it and the supporter's metal
// after it. Resolved from configs/season.json's items (rm/season.h) into plain colours and words, so the menus, the boards,
// the lobby, Browse Hosts, the HUD and the run's end draw it the same way (name_look_draw.h). Colours are 0xRRGGBB.

#include <cstdint>
#include <string>
#include <vector>

#include "rm/season.h"

namespace rmre5::namelook {

struct Look {
    bool plate = false;
    bool stripes = false;                 // the plate's style: stripes, else a gradient
    std::vector<std::uint32_t> colors;    // the plate's colours, left to right
    std::uint32_t line = 0;               // its lower edge (0 none)
    std::uint32_t ink = 0;                // the name's colour on it (0: the name's own)
    bool shine = false;                   // a highlight sweeps over the plate
    std::string title;                    // "WINTER SUMMIT" ("" none)
    std::string badge;                    // configs/icons/<badge>.png ("" none)
    std::uint32_t badgeTint = 0;
    bool badgeShine = false;
    bool colour = false;                  // the name's colour and glow
    std::uint32_t color = 0, glow = 0;
    std::vector<std::uint32_t> metal;     // the supporter's metal: dark, middle, light (empty none)
    std::string metalName;                // "GOLD"
    [[nodiscard]] bool Plain() const { return !plate && title.empty() && badge.empty() && !colour && metal.empty(); }
};

inline std::string Caps(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

/// The items a look names that the catalogue has (an older or newer partner's ids drop out), as colours and words.
inline Look Resolve(const rm::season::Catalogue& catalogue, const rm::season::Look& look) {
    using rm::season::Kind;
    Look out;
    const rm::season::Look known = rm::season::Known(catalogue, look);
    if (const rm::season::Item* p = catalogue.Find(known.plate)) {
        out.plate = true;
        out.stripes = p->style == "stripes";
        out.colors = p->colors;
        out.line = p->line;
        out.ink = p->ink;
        out.shine = p->shine;
    }
    if (const rm::season::Item* t = catalogue.Find(known.title)) out.title = Caps(t->text);
    if (const rm::season::Item* b = catalogue.Find(known.badge)) {
        out.badge = b->icon;
        out.badgeTint = b->tint;
        out.badgeShine = b->shine;
    }
    if (const rm::season::Item* c = catalogue.Find(known.colour)) {
        out.colour = true;
        out.color = c->color;
        out.glow = c->glow;
    }
    if (const rm::season::Tier* tier = catalogue.FindTier(known.tier)) {
        out.metal = tier->colors;
        out.metalName = Caps(tier->name);
    }
    return out;
}

/// `look` with `item` put on (its slot's item replaced); a set or an album changes nothing.
inline rm::season::Look Wearing(const rm::season::Catalogue& catalogue, rm::season::Look look, const std::string& item) {
    using rm::season::Kind;
    const rm::season::Item* it = catalogue.Find(item);
    if (it == nullptr) return look;
    switch (it->kind) {
        case Kind::Plate: look.plate = item; break;
        case Kind::Title: look.title = item; break;
        case Kind::Badge: look.badge = item; break;
        case Kind::Colour: look.colour = item; break;
        case Kind::Set:
            // The summit set: everything it gives, on at once.
            for (const std::string& g : it->grants) look = Wearing(catalogue, look, g);
            break;
        case Kind::Album: break;
        case Kind::Finish: look = rm::season::WearFinish(catalogue, std::move(look), it->gun, item); break;  // one a gun
    }
    return look;
}

}  // namespace rmre5::namelook
