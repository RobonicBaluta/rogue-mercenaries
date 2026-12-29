// Achievements in the game (desk card achievements; the user's answers on the Achievements workshop, 2026-12-10,
// https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z). Included by mod.cpp after season_drive.inc: configs\achievements.json
// loaded at the start (rm/achievements.h), the first look at a profile from before them, the card at the top for each one
// earned (4 s each, mid-fight too, clear of the HUD; the user's picks "a small card at the top" and "a sound"), and the
// ACHIEVEMENTS screen's NEW marks for one visit. The card itself is drawn by achievements_card.inc (after the HUD's pens).

struct AchievementCard {
    rm::achievements::Earned earned;
    int more = 0;            // a card for the ones after the first five at once: "+N MORE"
    int welcome = -1;        // the first look's card: how many past runs earned (-1 not it)
    int times = 0;           // a repeating one's count with this one (the tick reads it; the draw never reads the profile)
    std::vector<std::string> looks;  // what it gave ("NEW TITLE: GHOST"; rm::looks::NewLooks, a LADDER one's season items)
    double shownAt = -1.0;   // when its 4 s began (-1 still waiting)
};

struct AchievementClient {
    std::mutex mutex;  // the cards (the game's tick fills and times them, the overlay draws them)
    std::deque<AchievementCard> cards;
    rm::StringSet fresh;  // the ACHIEVEMENTS screen's NEW tags this visit (the ones not seen when it opened)
};
AchievementClient g_ach;

constexpr double kAchievementCardSeconds = 4.0;
constexpr std::size_t kAchievementCardsAtOnce = 5;  // more at once: one "+N MORE" card after them

// The game's own menu "decide" sound for a card (it reads the sound manager itself: no menu object needed).
void AchievementSound() {
    if (!engine::Caps().playMenu) return;
    __try {
        nativemenu::Sound(nativemenu::SoundKind::Decide, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void QueueAchievementCard(AchievementCard card) {
    std::lock_guard lock(g_ach.mutex);
    std::size_t waiting = 0;
    for (const AchievementCard& c : g_ach.cards) waiting += c.shownAt < 0.0 ? 1u : 0u;
    if (waiting >= kAchievementCardsAtOnce && card.welcome < 0) {
        // Past five at once (a long run's end, the first look): one card says how many more.
        if (!g_ach.cards.empty() && g_ach.cards.back().more > 0 && g_ach.cards.back().shownAt < 0.0) {
            ++g_ach.cards.back().more;
            return;
        }
        AchievementCard more;
        more.more = 1;
        g_ach.cards.push_back(std::move(more));
        return;
    }
    g_ach.cards.push_back(std::move(card));
}

// configs\achievements.json: the playable characters get their five each. The unlocked package lists them and earns none
// (the user's pick); a profile from before achievements gets its first look (its past runs counted, one card).
void LoadAchievements(const Paths& paths, const Settings& settings) {
    std::string text;
    if (!ReadText(paths.configDir / L"achievements.json", text)) {
        RM_LOGI("achievements: no configs\\achievements.json in this install; none");
        return;
    }
    std::vector<rm::achievements::CharacterName> names;
    for (const rm::CharacterDef& c : g->content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto cat = rm::achievements::LoadCatalogue(text, names, &error);
    if (!cat) {
        RM_LOGW("achievements: configs\\achievements.json does not read (%s); none this time", error.c_str());
        return;
    }
    const int total = rm::achievements::Total(*cat);
    // Their looks (rm/achievement_looks.h) join the season's catalogue, so they resolve here and on the partner's PC.
    lookpictures::SetTable(cat->pictures);
    if (g_season.catalogue) {
        const std::size_t before = g_season.catalogue->items.size();
        rm::looks::AddTo(*g_season.catalogue, *cat);
        RM_LOGI("achievements: %zu look(s) in the WARDROBE's catalogue", g_season.catalogue->items.size() - before);
    }
    g->run->SetAchievements(std::make_shared<const rm::achievements::Catalogue>(std::move(*cat)));
    SeasonResolveOwn();
    if (settings.everythingUnlocked) {
        RM_LOGI("achievements: %d listed; the unlocked package earns none", total);
        return;
    }
    const int welcome = g->run->WelcomeAchievements();
    if (welcome >= 0) {
        RM_LOGI("achievements: the first look: %d earned by the runs before", welcome);
        AchievementCard card;
        card.welcome = welcome;
        QueueAchievementCard(std::move(card));
    }
    g->run->AwardAchievements();
    RM_LOGI("achievements: %d listed, %d earned, %lld point(s)", total,
            rm::achievements::EarnedCount(*g->run->AchievementCatalogue(), g->run->profile()),
            static_cast<long long>(rm::achievements::Points(*g->run->AchievementCatalogue(), g->run->profile())));
}

int AchievementPortrait(const std::vector<rm::CharacterAvailability>& characters, const std::string& characterId,
                        const std::string& skinId);  // below

// What an achievement just gave, for its card: the PC's looks (`pc`: rm::looks::NewLooks of its batch), a server one's
// season items the first time (its repeats show on its title: DAILY CHAMPION x3).
std::vector<std::string> AchievementCardLooks(const rm::achievements::Earned& e, std::vector<std::string> pc) {
    const rm::achievements::Catalogue* cat = g->run->AchievementCatalogue();
    if (cat == nullptr) return {};
    const rm::achievements::Def* d = cat->Find(e.id);
    if (d == nullptr) return {};
    if (d->PcCounted()) return pc;
    std::vector<std::string> out;
    if (e.had > 0 || !g_season.catalogue) return out;
    for (const std::string& id : d->items) {
        const rm::season::Item* it = g_season.catalogue->Find(id);
        if (it == nullptr) continue;
        const bool picture = !it->picture.empty();
        const char* word = it->kind == rm::season::Kind::Title   ? "TITLE"
                           : it->kind == rm::season::Kind::Plate ? (picture ? "BANNER" : "PLATE")
                           : it->kind == rm::season::Kind::Badge ? (picture ? "EMBLEM" : "BADGE")
                                                                 : "NAME COLOUR";
        out.push_back(std::string("NEW ") + word + ": " + namelook::Caps(it->kind == rm::season::Kind::Title ? it->text : it->name));
    }
    return out;
}

// Each tick: what the run earned becomes cards, and the cards take their turns (4 s each), the sound with each.
void DriveAchievements(double now) {
    if (!g || !g->run) return;
    // Each character's bust for their emblem ("bust:<character>"), as ACHIEVEMENTS shows it (a mod's own picture), every 5 s.
    static double bustsAt = -1.0e9;
    if (now - bustsAt >= 5.0 && g->run->AchievementCatalogue() != nullptr) {
        bustsAt = now;
        const auto characters = g->run->Characters();
        std::map<std::string, int> busts;
        for (const rm::CharacterAvailability& c : characters) busts[c.id] = AchievementPortrait(characters, c.id, "");
        lookpictures::SetBusts(std::move(busts));
    }
    std::vector<rm::achievements::Earned> batch = g->run->TakeAchievements();
    std::vector<std::vector<std::string>> pcLooks;
    if (!batch.empty() && g->run->AchievementCatalogue() != nullptr)
        pcLooks = rm::looks::NewLooks(*g->run->AchievementCatalogue(), g->run->profile(), batch);
    for (std::size_t i = 0; i < batch.size(); ++i) {
        rm::achievements::Earned& e = batch[i];
        RM_LOGI("achievement: %s (%s, %s)%s", e.name.c_str(), e.id.c_str(), rm::achievements::MetalName(e.metal),
                e.credits > 0 ? (", +" + std::to_string(e.credits) + " Credits").c_str() : "");
        AchievementCard card;
        if (const auto mark = g->run->profile().achievements.earned.find(e.id); mark != g->run->profile().achievements.earned.end())
            card.times = mark->second.times;
        card.looks = AchievementCardLooks(e, i < pcLooks.size() ? std::move(pcLooks[i]) : std::vector<std::string>());
        for (const std::string& l : card.looks) RM_LOGI("achievement: %s gave %s", e.id.c_str(), l.c_str());
        card.earned = std::move(e);
        QueueAchievementCard(std::move(card));
    }
    bool sound = false;
    {
        std::lock_guard lock(g_ach.mutex);
        while (!g_ach.cards.empty() && g_ach.cards.front().shownAt >= 0.0 && now - g_ach.cards.front().shownAt >= kAchievementCardSeconds)
            g_ach.cards.pop_front();
        if (!g_ach.cards.empty() && g_ach.cards.front().shownAt < 0.0) {
            g_ach.cards.front().shownAt = now;
            sound = true;
        }
    }
    if (sound) AchievementSound();
}

// The card on screen now (none: false), and how long it has been up.
bool CurrentAchievementCard(AchievementCard& out, double now, double& age) {
    std::lock_guard lock(g_ach.mutex);
    if (g_ach.cards.empty() || g_ach.cards.front().shownAt < 0.0) return false;
    out = g_ach.cards.front();
    age = now - out.shownAt;
    return age >= 0.0 && age < kAchievementCardSeconds;
}

// A bust on the ACHIEVEMENTS tiles (CHARACTERS, UNLOCKS): a mod character's or outfit's own picture, not the costume
// slot it wears (MrPatriot's report, 2026-12-11: "HUNK has Chris' portrait": HUNK wears Chris's STARS costume, slot 2).
// A character: the outfit achmenus::LookSkin picks, as the CHARACTERS screen does; an outfit: its own picture. Unlike the
// CHARACTERS and SKINS screens, a mod that is not installed still shows its picture shipped in configs\portraits.
int CostumeOf(const std::vector<rm::CharacterAvailability>& characters, std::size_t index);  // mod.cpp, further down
int AchievementPortrait(const std::vector<rm::CharacterAvailability>& characters, const std::string& characterId,
                        const std::string& skinId) {
    if (!skinId.empty()) return BoardPortrait(characterId, skinId);
    for (std::size_t i = 0; i < characters.size(); ++i) {
        const rm::CharacterAvailability& c = characters[i];
        if (c.id != characterId) continue;
        const std::string chosen = static_cast<int>(i) == g->selectedCharacter ? g->selectedSkin : std::string();
        const std::string look = achmenus::LookSkin(c, chosen, ModReady, [](const std::string& id) { return g_modPortraits.count(id) > 0; });
        const auto pic = look.empty() ? g_modPortraits.end() : g_modPortraits.find(look);
        return pic != g_modPortraits.end() ? pic->second : CostumeOf(characters, i);
    }
    return -1;
}

// The ACHIEVEMENTS screen's tiles and their cards now.
achmenus::Built AchievementBuilt(const rm::RunController& run) {
    achmenus::Inputs in;
    in.cat = run.AchievementCatalogue();
    in.profile = &run.profile();
    in.live = run.AchievementLive();
    in.server = g_season.ach;
    in.characters = run.Characters();
    in.fresh = g_ach.fresh;
    in.now = SeasonNow();
    in.unlocked = !run.AchievementsCount();
    in.everything = AchievementLooksEverything();  // developer mode: Y wears any tile's looks
    in.season = g_season.catalogue ? &*g_season.catalogue : nullptr;  // the LADDER's looks by their names
    in.plain = Plain;
    in.portrait = [&characters = in.characters](const std::string& character, const std::string& skin) {
        return AchievementPortrait(characters, character, skin);
    };
    return achmenus::Build(in);
}

// ...the tiles (what A and Y act on, by index).
std::vector<nativemenu::Item> AchievementItems(const rm::RunController& run) { return AchievementBuilt(run).items; }

// The stage clear lists what the arena earned again (two at most, "+N MORE" after) and the nearest goal (the user's quick
// pick "almost there on the stage clear").
// `got`: the arena's (an online arena's on this PC since 2026-12-21: RunController::OnlineArenaAchievements).
void AddAchievementLines(nativemenu::StageClear& sc, const rm::RunController& run, const std::vector<rm::achievements::Earned>& got) {
    using Line = nativemenu::StageClear::Line;
    for (std::size_t i = 0; i < got.size() && i < 2; ++i)
        sc.did.push_back(Line{"ACHIEVEMENT", Upper(got[i].name), rm::achievements::MetalLabel(got[i].metal), "", -1, -1, false});
    if (got.size() > 2) sc.did.back().sub += "  +" + std::to_string(got.size() - 2) + " MORE";
    const rm::achievements::Catalogue* cat = run.AchievementCatalogue();
    if (cat == nullptr || !run.AchievementsCount()) return;
    const auto closest = rm::achievements::NearOnes(*cat, run.profile(), run.AchievementLive(), 0.15, 1);
    if (!closest.empty())
        sc.did.push_back(Line{"ALMOST THERE", Upper(closest[0].name), rm::achievements::NearText(closest[0]), "", -1, -1, false});
}
void AddAchievementLines(nativemenu::StageClear& sc, const rm::RunController& run) { AddAchievementLines(sc, run, run.ArenaAchievements()); }

// The run's end: each achievement the run earned as a chip among what it opened (six at most, then one for the rest).
// `got`: the run's (an online run's on this PC since 2026-12-21: RunController::OnlineRunAchievements).
void AddAchievementChips(nativemenu::RunEnd& end, const rm::RunController& run, const std::vector<rm::achievements::Earned>& got) {
    for (std::size_t i = 0; i < got.size() && i < 6; ++i) {
        const rm::achievements::Earned& e = got[i];
        const rm::achievements::Catalogue* cat = run.AchievementCatalogue();
        const rm::achievements::Def* d = cat != nullptr ? cat->Find(e.id) : nullptr;
        std::string sub = std::string(rm::achievements::MetalLabel(e.metal)) + ", +" +
                          std::to_string(cat != nullptr ? cat->PointsOf(e.metal) : 0) + " points";
        if (e.credits > 0) sub += ", +" + rm::season::Amount(e.credits) + " Credits";
        if (e.crates > 0) sub += e.crates > 1 ? ", " + std::to_string(e.crates) + " free crates" : std::string(", a free crate");
        end.unlocks.push_back({"ACHIEVEMENT   " + Upper(e.name), sub + ".", d != nullptr ? d->icon : std::string("trophy"),
                               0xFF000000u | rm::achievements::MetalColour(e.metal)});
    }
    if (got.size() > 6)
        end.unlocks.push_back({"+" + std::to_string(got.size() - 6) + " MORE ACHIEVEMENTS", "ACHIEVEMENTS in the Rogue menu.", "trophy", 0xFFE2B23Au});
}
void AddAchievementChips(nativemenu::RunEnd& end, const rm::RunController& run) { AddAchievementChips(end, run, run.RunAchievements()); }

// The run's end's RB (the Wardrobe out of the shop workshop's quick pick "wear from the run's end"): the run's achievements whose
// looks are not all worn yet.
std::vector<std::string> RunEndLooksToWear(const rm::RunController& run) {
    std::vector<std::string> tiles;
    const rm::achievements::Catalogue* cat = run.AchievementCatalogue();
    if (cat == nullptr) return tiles;
    const bool everything = AchievementLooksEverything();
    for (const rm::achievements::Earned& e : run.RunAchievements()) {
        if (std::find(tiles.begin(), tiles.end(), e.id) != tiles.end()) continue;
        if (rm::looks::TileLooks(*cat, run.profile(), e.id, everything).empty() || rm::looks::TileWorn(*cat, run.profile(), e.id, everything)) continue;
        tiles.push_back(e.id);
    }
    return tiles;
}

// RB there: each of them worn (one a slot: the last one's over the first's; a crate's look in a slot they fill comes off).
int WearRunEndLooks(rm::RunController& run) {
    const std::vector<std::string> tiles = RunEndLooksToWear(run);
    if (tiles.empty()) return 0;
    const bool everything = AchievementLooksEverything();
    const rm::season::Look before = AchievementLookWorn();
    for (const std::string& tile : tiles)
        if (!rm::looks::TileWorn(*run.AchievementCatalogue(), run.profile(), tile, everything)) run.WearTileLooks(tile, everything);
    const rm::season::Look after = AchievementLookWorn();
    for (const rm::season::Kind slot : {rm::season::Kind::Plate, rm::season::Kind::Title, rm::season::Kind::Badge, rm::season::Kind::Colour})
        if (!LookSlot(after, slot).empty() && LookSlot(after, slot) != LookSlot(before, slot)) run.ClearCrateLook(slot);
    AchievementLooksChanged();
    RM_LOGI("achievements: the run's end wears the looks of %zu achievement(s)", tiles.size());
    return static_cast<int>(tiles.size());
}

// ACHIEVEMENTS opened from the main menu: this visit's NEW tags are the ones not seen yet, and they count as seen now (the
// main row's NEW goes); the server's part is asked again (at most once a minute).
void OpenAchievements(rm::RunController& run) {
    g_ach.fresh = run.profile().achievements.unseen;
    const std::vector<std::string> seen(g_ach.fresh.begin(), g_ach.fresh.end());
    run.MarkAchievementsSeen(seen);
    AskSeason(Now());
}
