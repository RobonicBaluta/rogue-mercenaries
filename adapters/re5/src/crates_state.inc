// ---- The Credits crate (rm/crates.h; desk card shop, the user's answers on the Credits Shop and Crate workshop, 2026-12-27,
// https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh) ------------------------------------------------------------------------
// configs\crates.json's catalogue and what this player and the online partner wear from it: name looks (they join the season's
// catalogue, rm::crates::AddTo, and show where the achievements' do: ShownLook, one look a slot), gun finishes (over the season's
// on the same gun: SeasonFinishesWorn) and the stage clear pose. The menus, the opening and the wire are in crates_drive.inc.
struct CrateClient {
    std::optional<rm::crates::Catalogue> cat;
    review::Samples samples;
    // The online partner's, as the lobby's RogueMercenariesCrate says (rm::crates::WornWire), this catalogue's.
    std::string partnerWire = "-";
    rm::crates::Worn partner;
    // The last opening (ScreenId::CrateOpen): its crate, what it drew and kept, its reel's id, whether it was for show.
    std::string openedCrate;
    rm::crates::Opened opened;
    std::uint32_t openedId = 0;
    bool openedShow = false;
    std::int64_t scrapArmed = 0;  // X on a WARDROBE crate finish: armed, then X again within five seconds scraps it
    double scrapArmedAt = 0.0;
    std::string note, noteKey;    // the last press's outcome, on its square
    std::set<std::string> pictures;  // the picture keys added (gunlooks::AddFinishPictures)
    int tauntSlot = 0;               // the WARDROBE's TAUNTS: the slot A puts a taunt in
};
CrateClient g_crates;

// Developer mode and the unlocked package wear every name look and pose; the unlocked package opens a crate for show (nothing
// kept, nothing paid).
bool CratesEverything() { return g && (g->settings.everythingUnlocked || g->settings.developerMode); }
bool CratesForShow() { return g && g->settings.everythingUnlocked; }

// The name looks worn from the crates, slot by slot.
rm::season::Look CrateLookWorn() {
    if (!g_crates.cat || !g || !g->run) return {};
    return rm::crates::WornLooks(*g_crates.cat, g->run->profile(), CratesEverything());
}

// What this player wears from the crates (a drop a gun, the stage clear's pose, the taunts' set), or the online partner's as their
// wire says. RANDOM FROM MY SET at the clear: drawn from the set once an arena (the run's seed and the arena's number), so the
// wire tells the partner the one this arena's clear plays.
rm::crates::Worn CrateWorn(bool partner) {
    if (!g_crates.cat) return {};
    if (partner) return g_crates.partner;
    if (!g || !g->run) return {};
    const rm::Profile& profile = g->run->profile();
    rm::crates::Worn w = rm::crates::WornOf(*g_crates.cat, profile);
    g_crates.samples.Apply(w);
    w.taunts = rm::crates::WornTaunts(*g_crates.cat, profile, CratesEverything());
    std::uint64_t seed = 0x7A0A75ull ^ static_cast<std::uint64_t>(g->matchGeneration) * 0x9E3779B97F4A7C15ull;  // online: each match its own
    if (g->run->HasActiveRun()) seed ^= g->run->state().seed * 31ull + static_cast<std::uint64_t>(g->run->state().arena_index);
    w.pose = rm::crates::ClearPoseFor(*g_crates.cat, profile, CratesEverything(), seed);
    return w;
}

// The crate finishes worn, as the guns' models take them (SeasonFinishesWorn puts them before the season's: one a gun).
std::vector<FinishWorn> CrateFinishesWorn(bool partner) {
    std::vector<FinishWorn> out;
    if (!g_crates.cat) return out;
    for (const rm::crates::Worn::Drop& d : CrateWorn(partner).drops) {
        const rm::crates::Gun* gun = g_crates.cat->FindGun(d.gun);
        const rm::crates::Finish* f = g_crates.cat->FindFinish(d.finish);
        if (gun == nullptr || f == nullptr) continue;
        if (f->paint.design && (d.gun != f->paint.design->gun || d.wear < 0 || d.wear >= rm::crates::kWears ||
                                !f->layers[static_cast<std::size_t>(d.wear)])) continue;
        out.push_back(FinishWorn{gun->id, gun->model, gun->item, cratemenus::PictureKey(gun->id, f->id, d.pattern, d.wear),
                                 rm::crates::DropFinishKey(f->id, d.pattern, d.wear), rm::crates::DropPaint(*f, d.pattern, d.wear)});
    }
    return out;
}

// A crate finish is on the gun of this game item (a season finish on it shows only once that comes off).
bool CrateDropOnGun(std::uint32_t gameItem) {
    if (!g_crates.cat || !g || !g->run) return false;
    const rm::crates::Gun* gun = g_crates.cat->GunOfItem(gameItem);
    return gun && (g_crates.samples.on.count(gun->id) || rm::crates::WornOn(g->run->profile(), gun->id));
}

// A season finish put on this gun: the crate finish on it comes off (one finish a gun). True when one did.
bool TakeCrateDropOff(std::uint32_t gameItem) {
    if (!CrateDropOnGun(gameItem)) return false;
    const rm::crates::Gun* gun = g_crates.cat->GunOfItem(gameItem);
    g_crates.samples.on.erase(gun->id);
    if (!rm::crates::WornOn(g->run->profile(), gun->id)) return true;
    g->run->TakeOffCrateGun(gun->id);
    RM_LOGI("crates: the crate finish on the %s comes off (a season finish put on it)", gun->id.c_str());
    return true;
}

// The crate a name look comes from, for its WARDROBE row ("the Field Crate").
std::string CrateLookFrom(const std::string& item) {
    if (!g_crates.cat) return {};
    for (const rm::crates::Crate& c : g_crates.cat->crates) {
        if (std::find(c.looks.begin(), c.looks.end(), item) != c.looks.end()) return "the " + c.name;
    }
    return "a crate";
}
