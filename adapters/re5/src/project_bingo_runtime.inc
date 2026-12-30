// Project Bingo's enemies in an arena (desk project-bingo-re4-enemies, the user's answers of 2026-12-15): Los Iluminados' Leader
// and the Zealots he protects, the Bella Sisters' rage, El Gigante's fight, their lines, banners and credits. Part of
// mod.cpp, after DriveTraits. The rules and numbers: economy.json project_bingo; the units: bingo_units.h. Online (2026-12-25,
// desk project-bingo-online) the host's session makes them and online_bingo.inc registers them on both PCs; DriveBingo runs there too.

struct BingoUnits {
    int generation = -1;
    std::map<std::uintptr_t, bool> zealots;       // unit -> the Leader
    std::array<std::uintptr_t, 2> sisters{0, 0};  // type A, type B
    bool furious = false;
    std::uintptr_t giant = 0;
    std::uintptr_t giant2 = 0;  // his Nightmare's second (the Nightmare El Gigante workshop, 2026-12-23)
    std::uint8_t riders = 0;    // the players who climbed one of them this match (GiantNow::riders; online's GIANT SLAYERS)
    bingoprompt::Cue prompt = bingoprompt::Cue::None, shown = bingoprompt::Cue::None;
    int promptSlot = -1;
    bool cult = false;          // online: Los Iluminados' own arena, their Zealots made here as the mod's own (MISSIONARIES)
};
BingoUnits g_bingo;

// The parts met in the run, for its end's MOD ENEMIES (g_modEnemiesMet holds the mods folder's).
struct BingoMet {
    std::string run;
    std::vector<std::string> names;
};
BingoMet g_bingoMet;
void NoteBingoMet(const std::string& name) {
    const std::string& run = g->run->state().run_id;
    if (g_bingoMet.run != run) g_bingoMet = {run, {}};
    if (std::find(g_bingoMet.names.begin(), g_bingoMet.names.end(), name) == g_bingoMet.names.end()) g_bingoMet.names.push_back(name);
}
std::string BingoCredits(const std::string& run) {
    if (run.empty() || g_bingoMet.run != run || g_bingoMet.names.empty()) return {};
    const auto& cfg = g->content->economy().project_bingo;
    std::string who, by;
    for (const std::string& n : g_bingoMet.names) who += (who.empty() ? "" : ", ") + Plain(n);
    for (std::size_t i = 0; i < cfg.credits.size(); ++i) by += (i == 0 ? "" : i + 1 == cfg.credits.size() ? " and " : ", ") + Plain(cfg.credits[i]);
    return who + "\n(" + Plain(cfg.mod_name) + " by " + by + ")";
}

void ResetBingo() {
    if (g_bingo.generation == g->matchGeneration) return;
    g_bingo = {};
    g_bingo.generation = g->matchGeneration;
    bingounits::GiantEnd();
}

// Right before an arena begins: what it wants of the mod is read into memory (a few seconds, once a session each), or the
// arena goes without it (RunController::SetBingoReady).
void ReadyBingo() {
    rm::StringSet ready;
    const std::string part = OnlineArenaOwnsMatch() ? std::string() : g->run->PlannedBingo();
    static int askedGeneration = -1;
    static bingounits::Ready answer = bingounits::Ready::NotThere;
    if (!part.empty()) {
        if (askedGeneration != g->matchGeneration) {
            askedGeneration = g->matchGeneration;
            answer = bingounits::Prepare(part);  // the Zealots among the Majini: the cult's files
            const auto& cfg = g->content->economy().project_bingo;
            const std::string_view files = rm::bingo::FilesOf(part);
            const std::string name = Plain(files == rm::bingo::kCult ? cfg.cult.name : files == rm::bingo::kSisters ? cfg.sisters.name : cfg.giant.name);
            // The Zealots among the Majini come to most arenas: their refusal is told once a session (the log says each).
            static bool mixTold = false;
            if (answer != bingounits::Ready::Yes) {
                RM_LOGW("project bingo: arena %d goes without %s (%s, %d)", g->run->state().arena_index + 1, name.c_str(), part.c_str(), static_cast<int>(answer));
                if (part != rm::bingo::kZealots || !std::exchange(mixTold, true))
                    g->toasts.Push(name + (answer == bingounits::Ready::NoRoom || answer == bingounits::Ready::NeedsPatch
                                               ? ": not enough memory this time. MOD SETTINGS says more."
                                               : " could not come. MOD SETTINGS says more."));
            }
        }
        if (answer == bingounits::Ready::Yes) ready.insert(std::string(rm::bingo::FilesOf(part)));  // the Zealots': the cult's files
    }
    g->run->SetBingoReady(std::move(ready));
}

// The arena's own words: who plays in it, and the mod maker's name (the workshop's promise: "MOD BY CIXON64").
void BingoArenaBegan() {
    ResetBingo();
    const auto& cfg = g->content->economy().project_bingo;
    if (g->run->CultArena()) {
        // Before the arena's own second line (a build's element).
        const std::string banner = Upper(Plain(cfg.cult.name)) + " - MOD BY " + Upper(Plain(cfg.author));
        g->noticeNext = g->noticeNext.empty() ? banner : banner + "   " + g->noticeNext;
        // On one of their own maps "You hear chanting."; elsewhere its line away ("... Far from home.", the "Los Iluminados on
        // every map" workshop, 2026-12-25).
        g->toasts.Push(rm::CultLine(*g->content, g->run->PlannedMapKey()));
        NoteBingoMet(cfg.cult.name);
    }
}

// The class of the mod's to make for a spawn (0: the game's own, when the mod does not answer; never in silence).
std::uintptr_t BingoClassFor(const rm::SpawnRequest& r) {
    if (r.form.empty()) return 0;
    const std::uintptr_t dti = bingounits::ClassOf(r.form);
    static int logged = 0;
    if (dti == 0 && logged++ < 5) RM_LOGW("project bingo: no class for %s; the game's own %s comes", r.form.c_str(), r.unit_class.c_str());
    return dti;
}

// A unit of the mod's, just made (RegisterTraits' counterpart; El Gigante's `health` is his arena's).
void RegisterBingo(std::uintptr_t unit, const rm::SpawnRequest& r, double now, int health) {
    if (unit == 0 || r.form.empty() || OnlineArenaOwnsMatch() || !g->run->HasActiveRun()) return;
    ResetBingo();
    const auto& cfg = g->content->economy().project_bingo;
    const int profile = bingounits::Profile(unit);
    static int logged = 0;
    if (profile == 0) {
        RM_LOGW("project bingo: %s %08X (%s) is none of the mod's", r.form.c_str(), static_cast<unsigned>(unit), engine::ClassName(unit).c_str());
        return;  // the game's own in its place
    }
    if (logged++ < 30)
        RM_LOGI("project bingo: %s %08X (%s, the mod's profile %d)", r.form.c_str(), static_cast<unsigned>(unit), engine::ClassName(unit).c_str(), profile);
    if (r.form == rm::bingo::kZealot || r.form == rm::bingo::kLeader) {
        g_bingo.zealots[unit] = r.form == rm::bingo::kLeader;
        NoteNewEnemy("bingo:" + r.form);
        NoteBingoMet(cfg.cult.name);  // among the Majini too (the run's end credits them)
    } else if (r.form == rm::bingo::kSisterA || r.form == rm::bingo::kSisterB) {
        const bool first = g_bingo.sisters[0] == 0 && g_bingo.sisters[1] == 0;
        g_bingo.sisters[r.form == rm::bingo::kSisterA ? 0 : 1] = unit;
        // Her motions' speed is DriveTraits': faster once her sister is dead (DriveBingo).
        TraitState t;
        t.name = "Bella Sister";
        t.bornAt = t.lastHurt = now;
        UnitPosition(unit, t.at);
        g_traits[unit] = std::move(t);
        if (first) {
            g->toasts.Push(cfg.sisters.line);
            NoteNewEnemy("bingo:sisters");
            NoteBingoMet(cfg.sisters.name);
        }
    } else if (r.form == rm::bingo::kElGigante) {
        bingounits::GiantRules rules;
        rules.maxHp = health;
        rules.shot = cfg.giant.shot_share;
        rules.cut = cfg.giant.cut_share;
        rules.kneel = cfg.giant.kneel_mult;
        rules.retry = cfg.giant.retry_mult;
        rules.parasite = cfg.giant.parasite_hp;
        // His Nightmare's second: its own share of shots and climbs (60% of the health, one mark at half, one climb: the
        // workshop's "part"); its name and line are the Nightmare's (RegisterNightmareUnit), the banner stays theirs.
        const auto* view = r.second_boss ? g->run->Nightmare() : nullptr;
        if (view != nullptr && view->own != nullptr) {
            g_bingo.giant2 = unit;
            if (g_bingo.giant == unit) g_bingo.giant = 0;  // born where the first was freed: one fight, ticked once
            rules.shot = view->own->SecondTuning("shot_share", rules.shot);
            rules.cut = view->own->SecondTuning("cut_share", rules.cut);
            bingounits::GiantBegin(unit, rules);
            RM_LOGI("project bingo: %s %08X beside the first, health %d", view->own->second_name.c_str(), static_cast<unsigned>(unit), health);
            return;
        }
        g_bingo.giant = unit;
        bingounits::GiantBegin(unit, rules);
        g->toasts.Push(cfg.giant.line);
        // His Nightmare keeps its title (RegisterNightmareUnit's NIGHTMARE EL GIGANTE), with Project Bingo's credit after it.
        const auto* nm = g->run->Nightmare();
        g->notice = Upper(Plain(nm != nullptr ? nm->name : cfg.giant.name)) + " - MOD BY " + Upper(Plain(cfg.author));
        g->noticeUntil = now + 4.0;
        NoteNewEnemy("bingo:el_gigante");
        NoteBingoMet(cfg.giant.name);
    }
}

bool BingoAlive(std::uintptr_t unit) {
    const auto hp = unit != 0 ? engine::ReadHp(unit) : std::nullopt;
    return hp && hp->hp > 0;
}

// What a hit on a Zealot keeps: less near the standing Leader (zealots "robes").
double BingoGuardShare(std::uintptr_t enemy) {
    if (g_bingo.zealots.empty() || g_bingo.generation != g->matchGeneration) return 1.0;
    const auto it = g_bingo.zealots.find(enemy);
    if (it == g_bingo.zealots.end() || it->second) return 1.0;
    const auto& cult = g->content->economy().project_bingo.cult;
    float at[3];
    UnitPosition(enemy, at);
    for (const auto& [unit, leader] : g_bingo.zealots) {
        if (!leader || !BingoAlive(unit)) continue;
        float his[3];
        UnitPosition(unit, his);
        if (std::hypot(at[0] - his[0], at[2] - his[2]) <= cult.guard_radius) return 1.0 - cult.guard_cut;
    }
    return 1.0;
}

// The Leaders standing, for their tag (DrawMiniBossTagsIn: "KILL FIRST").
std::vector<std::uintptr_t> BingoLeaders() {
    std::vector<std::uintptr_t> out;
    if (g_bingo.generation != g->matchGeneration) return out;
    for (const auto& [unit, leader] : g_bingo.zealots) {
        if (leader && BingoAlive(unit)) out.push_back(unit);
    }
    return out;
}

void DriveBingo(double now) {
    static const bool installed = (InstallOnlineBingo(), true);  // the guest's receiver's answers (online_bingo.inc)
    (void)installed;
    // Its El Gigante drawn one part at a time, its own spawns of him too (bingo_units.cpp GuardGiantDraw), once a second.
    static double guardAt = 0.0;
    if (now >= guardAt) {
        guardAt = now + 1.0;
        bingounits::GuardDraw();
    }
    // Online: the host's session's arena, or the guest's copy of it, while it runs.
    const bool online = OnlineArenaOwnsMatch();
    online_run::HostSession* session = online && g->onlineWave.isHost ? OnlineHostSpecialsSession() : nullptr;
    const bool runs = online ? g->match.inMatch : g->run->HasActiveRun();
    // His arena is over (a win, a fall, a quit, another match): no unit made later at his address is taken for him.
    if ((g_bingo.giant != 0 || g_bingo.giant2 != 0) && (g_bingo.generation != g->matchGeneration || !g->match.inMatch || !runs)) {
        g_bingo.giant = g_bingo.giant2 = 0;
        bingounits::GiantEnd();
    }
    if (g_bingo.generation != g->matchGeneration) return;
    const bool active = online ? g->onlineWave.displayPhase == 1 : g->run->phase() == rm::Phase::ArenaActive && !GamePaused();
    // Both PCs have V3's local input. Only the host has fight slots and runs the damage rules below.
    g_bingo.prompt = bingoprompt::Cue::None;
    if (online && active && g->match.inMatch && (g_bingo.giant || g_bingo.giant2) &&
        !(g->onlineWave.downSeats & netprobe::LocalSeatBit(g->onlineWave.isHost))) {
        const auto local = engine::LocalPlayer();
        g_bingo.promptSlot = engine::HumanPlayerSlot(local);
        g_bingo.prompt = bingounits::OnlineGiantPrompt(local, g_bingo.promptSlot);
    }
    if (g_bingo.prompt == bingoprompt::Cue::None) g_bingo.shown = bingoprompt::Cue::None;
    if (!g->match.inMatch || !runs || !active) return;
    for (auto it = g_bingo.zealots.begin(); it != g_bingo.zealots.end();) it = BingoAlive(it->first) ? std::next(it) : g_bingo.zealots.erase(it);
    // The Sisters: when one falls the other is faster (sisters "pair").
    if (g_bingo.sisters[0] != 0 && g_bingo.sisters[1] != 0 && !g_bingo.furious) {
        const bool a = BingoAlive(g_bingo.sisters[0]), b = BingoAlive(g_bingo.sisters[1]);
        if (a != b) {
            g_bingo.furious = true;
            const std::uintptr_t left = g_bingo.sisters[a ? 0 : 1];
            const double speed = g->content->economy().project_bingo.sisters.enrage_speed;
            if (const auto t = g_traits.find(left); t != g_traits.end()) t->second.speed *= speed;
            g->notice = "HER SISTER IS FURIOUS";
            g->noticeUntil = now + 3.0;
            RM_LOGI("project bingo: one Bella Sister is dead; the other %08X moves x%.2f", static_cast<unsigned>(left), speed);
        } else if (!a) {
            g_bingo.furious = true;  // both fell at once
        }
    }
    // What he needs next stands on his bar (the user's "marks on his bar only"), not in a line of text.
    if (g_bingo.giant != 0) {
        // His Nightmare's second walks in once the first Cut on him is done (the workshop's "climb"; a Nightmare's second waiting
        // for it, RunController::CallNightmareSecond; nothing otherwise).
        const bingounits::GiantNow tick = bingounits::GiantTick(g_bingo.giant);
        g_bingo.riders = static_cast<std::uint8_t>(g_bingo.riders | tick.riders);
        if (tick.cutDone &&
            (session != nullptr ? session->CallNightmareSecond(now, "the first climb") : !online && g->run->CallNightmareSecond(now))) {
            RM_LOGI("project bingo: the first Cut on El Gigante is done: his Nightmare's second walks in");
        }
    }
    if (g_bingo.giant2 != 0) g_bingo.riders = static_cast<std::uint8_t>(g_bingo.riders | bingounits::GiantTick(g_bingo.giant2).riders);
}
