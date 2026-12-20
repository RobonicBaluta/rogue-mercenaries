#pragma once

// A campaign room's own units (2026-12-20, the Online: what broke workshop). The user's Furnace Facility of 20 Dec stayed at
// "Preparing online Rogue stage: clear any remaining enemies" until both left: two units of the room's own stood in RE5's
// enemy list from the load ("waiting for opponents/list (... count=2 ...)" from 16:49:19 on) and the host's arena waited for
// them to go, which nothing in that room does. Solo takes such a room as it is and spawns its boss beside them.
//
// A campaign area has no Mercenaries enemies of its own (the spawn gate is taken before it loads), so whatever its list holds
// before the match's first Rogue arena began is the room's own: the start does not wait for it, and the guest's watch of the
// arena's boss looks past it. What comes later (an arena's enemies, what END THIS ARENA left) is not, and still has to go.
// No game memory here.
#include <algorithm>
#include <cstdint>
#include <vector>

namespace rmre5::online_room {

class Units {
public:
    // Each tick of an online match with RE5's enemy list as it is now. `began`: an arena of ours has started in this match (or
    // is over). Returns the units taken as the room's own by this look, for the log. Once an arena began nothing is added for
    // the rest of the match; a unit no longer listed is let go (its address may be a new enemy's next).
    std::vector<std::uintptr_t> Look(int match, bool campaign, bool began, const std::vector<std::uintptr_t>& listed) {
        if (match != match_) {
            match_ = match;
            began_ = false;
            own_.clear();
        }
        std::erase_if(own_, [&](std::uintptr_t unit) { return std::find(listed.begin(), listed.end(), unit) == listed.end(); });
        began_ = began_ || began;
        std::vector<std::uintptr_t> taken;
        if (began_ || !campaign) return taken;
        for (const std::uintptr_t unit : listed) {
            if (!unit || Own(unit)) continue;
            own_.push_back(unit);
            taken.push_back(unit);
        }
        return taken;
    }
    bool Own(std::uintptr_t unit) const { return unit && std::find(own_.begin(), own_.end(), unit) != own_.end(); }
    const std::vector<std::uintptr_t>& own() const { return own_; }

private:
    int match_ = -1;
    bool began_ = false;
    std::vector<std::uintptr_t> own_;
};

}  // namespace rmre5::online_room
