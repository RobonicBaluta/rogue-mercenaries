// Engine-specific selection helpers for online_startup::Bridge.
// Include after mod state, engine helpers, online inventory game helpers, and
// the online_stage_startup.h / online_identity.h headers. Call on game thread
// under g->mutex. Every character and skin (M11b B4, online_character_pick.h):
// the first version took only the two BSAA actor classes.

struct OnlineStartupCatalog {
    std::vector<std::string> perks;
    std::vector<std::string> weapons, packs;
    online_selection::Digest digest{};
};

std::optional<OnlineStartupCatalog> OnlineBuildStartupCatalog(bool group) {
    if (!g || !g->content) return std::nullopt;
    OnlineStartupCatalog catalog;
    for (const auto& perk : g->content->perks()) if (perk.unlock_cost_credits > 0) catalog.perks.push_back(perk.id);
    for (const auto& weapon : g->content->weapons()) if (weapon.unlock_cost_credits > 0) catalog.weapons.push_back(weapon.id);
    if (group) {
        for (const auto& gun : g->content->named_weapons())
            if (gun.needs_mod && !gun.custom) catalog.packs.push_back(gun.id);
        std::sort(catalog.packs.begin(), catalog.packs.end());
    }
    std::sort(catalog.perks.begin(), catalog.perks.end());
    std::sort(catalog.weapons.begin(), catalog.weapons.end());
    std::vector<std::uint8_t> bytes;
    if (!online_selection::CatalogBytes(catalog.perks, catalog.weapons, bytes, catalog.packs)) return std::nullopt;
    const auto digest = online::HashCatalog(bytes);
    if (!digest) return std::nullopt;
    catalog.digest = *digest;
    return catalog;
}

// Resolve a group actor through the roster's player slot. Transport member numbers
// are independent. Keep the pair's original local/remote scan.
std::optional<std::uintptr_t> OnlineStartupActor(bool peer) {
    std::uintptr_t manager = 0, local = 0, remote = 0;
    const auto group = netprobe::CurrentGroup();
    unsigned seen = 0;
    if (!engine::Caps().players || !SafeRead(re5::addr::kSPlayerInstance, manager) || !manager) return std::nullopt;
    for (int i = 0; i < 4; ++i) {
        std::uintptr_t object = 0;
        if (!SafeRead(manager + re5::off::kSPlayerList + static_cast<std::size_t>(i) * 4, object)) return std::nullopt;
        if (!object || IsBackupPartner(object)) continue;  // Josh's Sheva (desk josh-online): neither player
        if (!engine::IsKindOf(object, re5::addr::kDtiUPlayer)) return std::nullopt;
        std::int32_t control = -1;
        if (!SafeRead(object + re5::off::kPlayerControl, control)) return std::nullopt;
        if (!group.Pair()) {
            const int seat = group.RunSeat(ReadOr<std::uint8_t>(object + re5::off::kPlayerNumber, 0xFF));
            if (seat < 0 || (seen & (1u << seat)) || control != (seat == group.localRunSeat ? 0 : 2)) return std::nullopt;
            seen |= 1u << seat;
            if (control == 2 && group.RemoteSeat(netprobe::CurrentPeer()) != seat) continue;
        }
        if (control == 0) { if (local) return std::nullopt; local = object; }
        else if (control == 2) { if (remote) return std::nullopt; remote = object; }
        else return std::nullopt;
    }
    if (!group.Pair() && seen != (1u << group.players) - 1) return std::nullopt;
    if (!local || !remote || engine::LocalPlayer() != local) return std::nullopt;
    return peer ? remote : local;
}

bool OnlineStartupActorMatches(const online_selection::Selection& selection, bool peer) {
    const auto actor = OnlineStartupActor(peer);
    if (!actor) return false;
    const auto cls = engine::ClassName(*actor);
    const std::string classCharacter = engine::CharacterIdForClass(cls);
    const rm::CharacterDef* def = g->content->FindCharacter(selection.character);
    const bool shows = !classCharacter.empty() && def != nullptr && rm::FindSkin(*def, selection.skin) != nullptr &&
                       ClassShows(*g->content, classCharacter, selection.character, selection.skin);
    static int refusals = 0;
    if (!shows && refusals++ < 8) {
        RM_LOGW("online startup: the %s's %s/%s is not what its %s shows", peer ? "peer" : "local player", selection.character.c_str(),
                selection.skin.c_str(), cls.c_str());
    }
    return shows;
}

std::optional<rm::OnlineSeatContext> OnlineStartupSeatContext(const online_selection::Selection& selection,
                                                              const OnlineStartupCatalog& catalog) {
    if (!online_selection::MatchesCatalog(selection, catalog.digest, catalog.perks.size(), catalog.weapons.size() + catalog.packs.size())) return std::nullopt;
    rm::OnlineSeatContext context;
    context.equipped = selection.equipped;
    for (std::size_t i = 0; i < catalog.perks.size(); ++i)
        if (online_selection::Unlocked(selection.unlockedPerks, selection.perkCount, i)) context.unlocked_perks.insert(catalog.perks[i]);
    for (std::size_t i = 0; i < catalog.weapons.size(); ++i)
        if (online_selection::Unlocked(selection.unlockedWeapons, selection.weaponCount, i)) context.unlocked_weapons.insert(catalog.weapons[i]);
    // The owner's character and skin (its menu would not offer a locked one or a mod skin without its files); a mod skin
    // is drawn from each machine's own files, so the other one sees the costume it has there.
    ClaimCharacter(*g->content, selection.character, selection.skin, context);
    context.placeable_weapons = start_items::PlaceableWeapons(*g->content, OnlineStartItemFacts());
    // Ascension's kept curse of the seat's player (2026-12-28, "Online: the next batch"): the run's Cursed start gives it again
    // (RunController::GrantAscensionCurse). Numbered in the stops' curses, the same file on both PCs; out of range: none.
    const auto& curses = g->content->stops().curses;
    if (selection.keptCurse > 0 && selection.keptCurse <= curses.size()) context.kept_curse = curses[selection.keptCurse - 1u];
    return context;
}

bool OnlineValidateStartupSelection(const online_selection::Selection& selection, bool peer,
                                    const OnlineStartupCatalog& catalog, const rm::Capabilities& sharedCaps) {
    if (!g || !g->content || !OnlineStartupActorMatches(selection, peer)) return false;
    const auto context = OnlineStartupSeatContext(selection, catalog);
    if (!context) return false;
    // RunController performs character/skin, perk category, capability and
    // claimed unlock checks with no store and no effect on either profile.
    rm::RunControllerOptions options;
    options.capabilities = sharedCaps;
    rm::RunController sandbox(g->content, {}, options);
    if (!sandbox.SetOnlineSeatContext(0, *context).ok() || !sandbox.StartRun(selection.character, 1, selection.skin).ok()) return false;
    return true;
}

// A seat as the host's session makes it. `dayPerks`: the co-op daily's perks of this seat (the host's session gives them; the
// selection has none).
std::optional<rm::OnlineSeatContext> OnlineStartContext(const online_selection::Selection& selection, const OnlineStartupCatalog& catalog,
                                                        const std::vector<std::string>* dayPerks) {
    auto context = OnlineStartupSeatContext(selection, catalog);
    if (!context || !dayPerks) return context;
    context->equipped = {};
    for (const std::string& id : *dayPerks) {
        const rm::PerkDef* perk = g->content->FindPerk(id);
        const int slot = !perk ? -1 : perk->category == rm::PerkCategory::Style ? 0 : perk->category == rm::PerkCategory::Supply ? 1 :
                         perk->category == rm::PerkCategory::Support ? 2 : -1;
        if (slot < 0) continue;
        context->equipped[static_cast<std::size_t>(slot)] = id;
        context->unlocked_perks.insert(id);
    }
    return context;
}

// What this PC's player has in hand as the run starts (online_start_items.h StartHands), from a run of its own made as the
// host's session makes the seat's: the outfit's rules, the run's pistol, and the supply perk's gun that takes a starting gun's
// place.
start_items::StartHands OnlineStartHandsOf(const online_selection::Selection& selection, const OnlineStartupCatalog& catalog,
                                           const rm::Capabilities& caps, const std::vector<std::string>* dayPerks) {
    start_items::StartHands hands;
    const auto context = OnlineStartContext(selection, catalog, dayPerks);
    if (!context) return hands;
    const auto run = [content = g->content, ctx = *context, caps, character = selection.character, skin = selection.skin] {
        rm::RunControllerOptions options;
        options.capabilities = caps;
        auto made = std::make_unique<rm::RunController>(content, rm::Profile{}, options);
        if (!made->SetOnlineSeatContext(0, ctx).ok() || !made->StartRun(character, 1, skin).ok()) made.reset();
        return made;
    };
    const auto sandbox = run();
    if (!sandbox) return hands;
    const rm::SkinBuild& build = sandbox->state().character.build;
    // A rolled loadout (none since the pistol-only start) could differ from the host's: the hands then keep theirs.
    const rm::WeaponBaseDef* start = g->content->FindWeapon(sandbox->state().loadout.weapon_id);
    if (g->content->loadouts().budget == 0 || (start && start->id == build.starting_weapon)) hands.runGun = sandbox->state().loadout.weapon_id;
    hands.pistolInHand = build.pistol_in_hand;
    hands.onlyBuild = build.only_build_weapons;
    hands.buildGuns = build.more_starting_weapons;
    if (!build.starting_weapon.empty()) hands.buildGuns.insert(hands.buildGuns.begin(), build.starting_weapon);
    hands.replacedBy = [run, known = std::make_shared<std::map<std::string, std::string>>()](const std::string& gun) {
        if (const auto it = known->find(gun); it != known->end()) return it->second;
        const auto probe = run();
        const std::string by = probe && probe->SwapStartingWeapon(gun).ok() ? probe->StartingGunReplacedBy() : std::string();
        return (*known)[gun] = by;
    };
    return hands;
}

// `dailySeat` (DAILY FOR TWO, online_daily_two.h): the day's seat for this PC, played in place of the menu's pick, with no
// perks of the profile's (the host's session gives each seat the day's).
std::optional<online_selection::Selection> OnlineCaptureStartupSelection(const OnlineStartupCatalog& catalog,
                                                                        const rm::Capabilities& localCaps,
                                                                        const OnlinePick* dailySeat = nullptr) {
    if (!g || !g->run) return std::nullopt;
    const auto actor = OnlineStartupActor(false);
    if (!actor) return std::nullopt;
    const auto cls = engine::ClassName(*actor);
    online_selection::Selection selection;
    {
        const auto characters = g->run->Characters();
        std::string chosenCharacter, chosenSkin, why;
        if (g->selectedCharacter >= 0 && g->selectedCharacter < static_cast<int>(characters.size())) {
            const auto& c = characters[static_cast<std::size_t>(g->selectedCharacter)];
            if (const rm::SkinAvailability* skin = SelectedSkin(c)) {
                chosenCharacter = c.id;
                chosenSkin = skin->id;
            }
        }
        // The costume slot of the actor's own seat (game work +0x600 + 4 * seat): the guest is seat 1.
        const auto gw = ReadOr<std::uintptr_t>(ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0) + re5::off::kGameWork, 0);
        const int seat = std::clamp<int>(ReadOr<std::uint8_t>(*actor + re5::off::kPlayerNumber, 0), 0, 3);
        const int costume = gw ? ReadOr<std::int32_t>(gw + re5::off::kGameWorkCharacter + static_cast<std::size_t>(seat) * 4, -1) : -1;
        const auto pick = dailySeat ? online_daily::PickDaily(*g->content, engine::CharacterIdForClass(cls), *dailySeat, why)
                                    : PickOnlineCharacter(*g->content, characters, engine::CharacterIdForClass(cls), chosenCharacter, chosenSkin, costume, why);
        static std::string logged;
        const std::string line = pick ? cls + " plays " + pick->character + " (" + pick->skin + ")" + (dailySeat ? " for the co-op daily" : "")
                                      : cls + ": " + why;
        if (line != logged) {
            logged = line;
            RM_LOGI("online startup: %s (menu %s/%s, seat %d costume slot %d)", line.c_str(), chosenCharacter.empty() ? "-" : chosenCharacter.c_str(),
                    chosenSkin.empty() ? "-" : chosenSkin.c_str(), seat, costume);
        }
        if (!pick) return std::nullopt;
        selection.character = pick->character;
        selection.skin = pick->skin;
    }
    selection.catalogDigest = catalog.digest;
    for (std::size_t i = 0; i < rm::cap::kAll.size(); ++i)
        if (localCaps.Has(rm::cap::kAll[i])) selection.capabilities |= static_cast<std::uint16_t>(1u << i);
    selection.perkCount = static_cast<std::uint16_t>(catalog.perks.size());
    selection.weaponCount = static_cast<std::uint16_t>(catalog.weapons.size());
    const auto& profile = g->run->profile();
    const std::vector<std::string> unlockedPerks(profile.unlocked_perks.begin(), profile.unlocked_perks.end());
    const std::vector<std::string> unlockedWeapons(profile.unlocked_weapons.begin(), profile.unlocked_weapons.end());
    if (!online_selection::BuildBits(catalog.perks, unlockedPerks, selection.unlockedPerks) ||
        !online_selection::BuildBits(catalog.weapons, unlockedWeapons, selection.unlockedWeapons) ||
        !online_selection::PutPacks(selection, catalog.packs, g->run->installed_mod_weapons())) return std::nullopt;
    if (const auto found = profile.equipped_perks.find(selection.character); found != profile.equipped_perks.end() && !dailySeat) {
        for (const auto& id : found->second) {
            const auto* perk = g->content->FindPerk(id);
            if (!perk) return std::nullopt;
            int slot = perk->category == rm::PerkCategory::Style ? 0 : perk->category == rm::PerkCategory::Supply ? 1 :
                       perk->category == rm::PerkCategory::Support ? 2 : -1;
            if (slot < 0 || !selection.equipped[static_cast<std::size_t>(slot)].empty()) return std::nullopt;
            selection.equipped[static_cast<std::size_t>(slot)] = id;
        }
    }
    // Ascension's kept curse (2026-12-28, "Online: the next batch"): this player's own, as this PC's profile keeps it (a run
    // left or lost before an arena was cleared, solo or online), for the host's run's Cursed start. The co-op daily has no
    // levels: none goes.
    if (!dailySeat && !profile.ascension.kept_curse.empty() && !profile.ascension.kept_curse.front().empty()) {
        const auto& curses = g->content->stops().curses;
        const auto at = std::find(curses.begin(), curses.end(), profile.ascension.kept_curse.front());
        if (at != curses.end() && at - curses.begin() < 255) selection.keptCurse = static_cast<std::uint8_t>(at - curses.begin() + 1);
        static std::string told;
        if (told != profile.ascension.kept_curse.front()) {
            told = profile.ascension.kept_curse.front();
            RM_LOGI("online ascension: this player's kept curse %s goes with the selection%s", told.c_str(),
                    selection.keptCurse ? " (a Cursed start gives it again)" : " (not one of the stops' curses: not sent)");
        }
    }
    if (!OnlineValidateStartupSelection(selection, false, catalog, localCaps)) return std::nullopt;
    return selection;
}

// Bind these to online_startup::Callbacks on the game thread. Pass only the
// intersection of both peers' runtime-verified capability masks.
std::optional<online_startup::SandboxSetup> OnlineMakeStartupSandbox(const online_selection::Selection& host,
                                                                     const online_selection::Selection& guest,
                                                                     const OnlineStartupCatalog& catalog,
                                                                     const rm::Capabilities& sharedCaps) {
    if (!OnlineValidateStartupSelection(host, false, catalog, sharedCaps) ||
        !OnlineValidateStartupSelection(guest, true, catalog, sharedCaps)) return std::nullopt;
    const auto one = OnlineStartupSeatContext(host, catalog);
    const auto two = OnlineStartupSeatContext(guest, catalog);
    if (!one || !two) return std::nullopt;
    online_startup::SandboxSetup setup;
    setup.profile = online_run::OnlineRunProfile(g->run->profile());  // M11b B2: the host's bosses beaten open the run's content
    setup.host = *one;
    setup.guest = *two;
    if (!setup.host.kept_curse.empty() || !setup.guest.kept_curse.empty())
        RM_LOGI("online ascension: kept curses from the lobby: the host's %s, the guest's %s (a Cursed start gives each its own again)",
                setup.host.kept_curse.empty() ? "none" : setup.host.kept_curse.c_str(),
                setup.guest.kept_curse.empty() ? "none" : setup.guest.kept_curse.c_str());
    RM_LOGI("online startup: the run opens with the host's %zu bosses beaten", setup.profile.stats.bosses_beaten.size());
    std::string missing;
    for (const rm::WeaponBaseDef& w : g->content->weapons())
        if (setup.host.placeable_weapons.count(w.id) == 0) missing += (missing.empty() ? "" : ", ") + w.id;
    RM_LOGI("online startup: %zu of %zu guns can be offered in the shop and the rewards%s%s", setup.host.placeable_weapons.size(),
            g->content->weapons().size(), missing.empty() ? "" : "; not loaded or no gun of its own: ", missing.c_str());
    return setup;
}
