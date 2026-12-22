// ---- The Signal Flare (signal_flare.h; configs/stops.json "flare") --------------------------------------------------------
// The adapter's part of the stop (the Next Improvements workshop, 2026-12-10, kept as drawn with a 45 s hold): who stands in a
// hold's ring (the run keeps its clock, RunController::NoteHold) and the flare's burn at its middle; the next arena's crate, a
// time statue at its spot that lands a moment after the arena starts, broken open in OpenChests (RunController::TakeStopCrate);
// the next arena's Majini blinded in its first seconds (Keep it). The ring and the markers are drawn by DrawSignalFlare. Solo
// and split screen only: the stop is left out of online runs (rm::StopOnlineGap). Included by mod.cpp after the elites' state.

struct FlareBlindMark {
    double seenAt = -1.0;     // when it was first seen alive
    double stunnedAt = -1.0;  // its first stun (-1: none yet)
};

struct FlareState {
    std::uint64_t key = ~0ull;  // the arena it is for (the match, the arena's number); ~0: none
    int generation = -1;        // the match its statue stands in
    // Light it: the ring.
    bool someoneIn = false;
    double lastAt = -1.0;  // the last frame's time (the hold's step; -1 after a pause)
    double burnAt = 0.0;   // the flare's next burn
    bool burnLogged = false;
    double inLoggedAt = -100.0;
    int heldLogged = 0;  // the last 15 s of the hold logged
    double clockAt = -1.0;  // when its clock last moved (the arena's start before): END THIS ARENA after a minute stopped
    // Throw it and run: the crate.
    std::array<double, 3> crateSpot{};
    std::uintptr_t crateUnit = 0;
    double cratePlaceAt = 0.0;  // when it lands (0: down, taken, given up or none)
    int crateFailures = 0;
    bool crateStood = false;  // its statue stands
    bool crateTaken = false;
    // Keep it: the blinding.
    double firstEnemyAt = -1.0;
    std::map<std::uintptr_t, FlareBlindMark> blind;
    int blinded = 0;
    bool blindNoticed = false;
    bool blindLogged = false;
};
FlareState g_flare;
int g_flareCrateLostArena = -1;  // the arena whose crate never stood (kept past g_flare's reset for its stage end)
constexpr double kFlareCrateLandSeconds = 4.0;  // "the crate lands in your next arena": a moment after it starts
constexpr int kFlareCrateTries = 5;
constexpr double kFlareBurnEvery = 1.5;          // the flare's burn, again
constexpr float kFlareGuardReach = 1500.0f;      // an elite this near the crate (15 m) is its guard on the card
// The flare's burn: the element burn's look (settings element_effects "burn"; rmEffects, loaded in any run for the elites).
constexpr const char* kFlareBurnLook = "effect\\efl\\wp\\wp21\\wp21f3|effect\\efl\\wp\\wp21\\wp2103";

float FlareMeters(const float a[3], const std::array<double, 3>& b) {
    const double dx = a[0] - b[0], dz = a[2] - b[2];
    return static_cast<float>(std::sqrt(dx * dx + dz * dz) / 100.0);
}

flare::Ring FlareRing(const std::array<double, 3>& at, double radius) {
    flare::Ring r;
    r.at = {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])};
    if (radius > 0.0) r.radius = static_cast<float>(radius);
    return r;
}

// Keep it: each enemy out within `seconds` of the arena's first is flashed as soon as it can take it (not while it climbs
// in), and flashed again as the stun ends until `seconds` from its first stun. Not the boss (React's own rule), nor online the
// host's boss or champion (2026-12-22, card E: online_flare_drive.inc runs this on the host).
void DriveFlareBlind(double now, double seconds) {
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || e.object == 0 || e.object == g->boss.unit || (IsOnlineMercenaries() && IsArenaBoss(e.object))) continue;
        if (g_flare.firstEnemyAt < 0.0) g_flare.firstEnemyAt = now;
        const auto [it, fresh] = g_flare.blind.try_emplace(e.object);
        FlareBlindMark& b = it->second;
        if (fresh) b.seenAt = now;
        if (b.stunnedAt < 0.0) {
            // Out too late, or never able to take it in its own window (a class without the flash's stun).
            if (!flare::Blinds(g_flare.firstEnemyAt, b.seenAt, seconds) || now - b.seenAt > seconds) continue;
            if (React(e.object, Reaction::Flash, now, true)) {
                b.stunnedAt = now;
                ++g_flare.blinded;
                if (!g_flare.blindNoticed) {
                    g_flare.blindNoticed = true;
                    g->notice = "THE FLARE BLINDS THEM";
                    g->noticeUntil = now + 3.0;
                }
            }
            continue;
        }
        if (!flare::KeepBlind(b.stunnedAt, now, seconds)) continue;
        const std::string action = engine::CurrentActionName(e.object);
        const bool flashed = action.size() > 8 && action.compare(action.size() - 8, 8, "DmgFlash") == 0;
        if (!flashed && !DyingAction(action)) (void)React(e.object, Reaction::Flash, now, true);
    }
    if (!g_flare.blindLogged && g_flare.firstEnemyAt >= 0.0 && now - g_flare.firstEnemyAt > 2.0 * seconds) {
        g_flare.blindLogged = true;
        RM_LOGI("flare: %d of %zu Majini seen in the arena's first %.0f s were blinded", g_flare.blinded, g_flare.blind.size(), seconds);
    }
}

void DriveSignalFlare(double now) {
    rm::RunController& run = *g->run;
    const rm::StopArenaMods* mods = run.HasActiveRun() ? run.ArenaStopMods() : nullptr;
    const bool online = OnlineArenaOwnsMatch() || IsOnlineMercenaries();
    const bool flareArena = mods != nullptr && !online && g->match.inMatch &&
                            (mods->hold_seconds > 0.0 || mods->crate || mods->blind_seconds > 0.0);
    const std::uint64_t key =
        flareArena ? (static_cast<std::uint64_t>(g->matchGeneration) << 8) | static_cast<std::uint64_t>(run.state().arena_index) : ~0ull;
    if (key != g_flare.key) {
        // The last arena's crate still standing goes with it.
        if (g_flare.crateUnit != 0 && g->match.inMatch && g_flare.generation == g->matchGeneration) {
            const float pos[3] = {static_cast<float>(g_flare.crateSpot[0]), static_cast<float>(g_flare.crateSpot[1]),
                                  static_cast<float>(g_flare.crateSpot[2])};
            const bool gone = world::RetireChest(g_flare.crateUnit, pos);
            RM_LOGI("flare: the crate left standing %s (the arena is over)", gone ? "is taken away" : "was already gone");
        }
        g_flare = FlareState{};
        g_flare.key = key;
        g_flare.generation = g->matchGeneration;
        if (flareArena) {
            if (mods->hold_seconds > 0.0) {
                if (const auto ring = run.HoldRing()) {
                    RM_LOGI("flare: arena %d, hold the ring at %.0f %.0f %.0f (%.0f across) for %.0f s; the clock runs only while a "
                            "player stands in it",
                            run.state().arena_index, (*ring)[0], (*ring)[1], (*ring)[2],
                            2.0 * (mods->ring_radius > 0.0 ? mods->ring_radius : flare::kRingRadius), mods->hold_seconds);
                } else {
                    RM_LOGW("flare: arena %d, a hold with no ring (no map known): its clock runs by itself, %.0f s", run.state().arena_index,
                            mods->hold_seconds);
                }
                g_flare.clockAt = now;
                g->notice = "HOLD THE FLARES RING   " + flare::Clock(mods->hold_seconds);
                g->noticeUntil = now + 5.0;
            }
            if (mods->crate) {
                g_flareCrateLostArena = -1;
                if (const auto spot = run.StopCrateSpot()) {
                    g_flare.crateSpot = *spot;
                    g_flare.cratePlaceAt = now + kFlareCrateLandSeconds;
                    RM_LOGI("flare: arena %d, the crate comes down at %.0f %.0f %.0f in %.0f s", run.state().arena_index, (*spot)[0],
                            (*spot)[1], (*spot)[2], kFlareCrateLandSeconds);
                } else {
                    RM_LOGW("flare: arena %d, the crate has no spot on this map (no chest spot nor spawn point known): none here",
                            run.state().arena_index);
                    g_flareCrateLostArena = run.state().arena_index;
                }
            }
            if (mods->blind_seconds > 0.0) {
                RM_LOGI("flare: arena %d, every Majini out in its first %.0f s is blinded", run.state().arena_index, mods->blind_seconds);
            }
        }
    }
    if (!flareArena) return;
    const bool paused = GamePaused();

    // Light it: a standing player in the ring (either, split screen) runs its clock; the game's pause stops it.
    if (mods->hold_seconds > 0.0) {
        if (const auto ring = run.HoldRing()) {
            const flare::Ring r = FlareRing(*ring, mods->ring_radius);
            bool in = false;
            for (int seat = 0; seat < std::max(1, run.SeatCount()); ++seat) {
                const std::uintptr_t player = engine::HumanPlayerInSlot(seat);
                const auto hp = player ? engine::ReadHp(player) : std::nullopt;
                if (!player || !hp || hp->hp <= 0) continue;
                float p[3] = {};
                UnitPosition(player, p);
                in = in || flare::InRing(r, p);
            }
            if (paused) {
                g_flare.lastAt = -1.0;
            } else {
                const double dt = g_flare.lastAt >= 0.0 ? now - g_flare.lastAt : 0.0;
                g_flare.lastAt = now;
                const double step = flare::HoldStep(dt, in);
                if (step > 0.0) {
                    run.NoteHold(step);
                    g_flare.clockAt = now;
                }
            }
            if (in != g_flare.someoneIn) {
                g_flare.someoneIn = in;
                if (now - g_flare.inLoggedAt > 3.0) {
                    g_flare.inLoggedAt = now;
                    RM_LOGI("flare: %s the ring, %.1f of %.0f s held", in ? "in" : "out of", run.HeldSeconds(), mods->hold_seconds);
                }
            }
            const int held15 = static_cast<int>(run.HeldSeconds() / 15.0);
            if (held15 > g_flare.heldLogged) {
                g_flare.heldLogged = held15;
                RM_LOGI("flare: %.0f of %.0f s held", run.HeldSeconds(), mods->hold_seconds);
            }
            // The flare burning at its middle.
            if (!paused && now >= g_flare.burnAt && engine::Caps().effectsAt) {
                g_flare.burnAt = now + kFlareBurnEvery;
                const float at[3] = {r.at[0], r.at[1] + 20.0f, r.at[2]};
                std::string shown;
                // A loop until stopped (TimedLook in mod.cpp): each burn stopped a moment after the next one starts.
                for (const std::string& path : Alternatives(kFlareBurnLook)) {
                    if (!LooksStoppable()) break;
                    if (const std::uint32_t id = engine::StartEffectAt(path.c_str(), at, 1.0f)) {
                        StopLookAt(id, now + kFlareBurnEvery + 0.3);
                        shown = path;
                        break;
                    }
                }
                if (!g_flare.burnLogged) {
                    g_flare.burnLogged = true;
                    RM_LOGI("flare: its burn %s", shown.empty() ? "is not in memory (the ring alone)" : ("plays: " + shown).c_str());
                }
            }
        }
    }

    // Throw it and run: the crate lands, a time statue at its spot (tried again a moment later, five times at most).
    if (mods->crate && !paused && g_flare.cratePlaceAt > 0.0 && now >= g_flare.cratePlaceAt && world::Available()) {
        const float pos[3] = {static_cast<float>(g_flare.crateSpot[0]), static_cast<float>(g_flare.crateSpot[1]),
                              static_cast<float>(g_flare.crateSpot[2])};
        g_flare.crateUnit = world::PlaceChest(pos, 30);
        if (g_flare.crateUnit != 0) {
            g_flare.cratePlaceAt = 0.0;
            g_flare.crateStood = true;
            RM_LOGI("flare: the crate is down at %.0f %.0f %.0f -> %08X", pos[0], pos[1], pos[2], static_cast<unsigned>(g_flare.crateUnit));
            g->notice = "THE CRATE IS DOWN   BREAK IT OPEN";
            g->noticeUntil = now + 4.0;
        } else if (++g_flare.crateFailures >= kFlareCrateTries) {
            g_flare.cratePlaceAt = 0.0;
            g_flareCrateLostArena = run.state().arena_index;
            RM_LOGW("flare: the crate never stood at %.0f %.0f %.0f (%d tries): none this arena", pos[0], pos[1], pos[2], g_flare.crateFailures);
        } else {
            g_flare.cratePlaceAt = now + 2.5;
            if (g_flare.crateFailures == 1) RM_LOGW("flare: the crate was not placed at %.0f %.0f %.0f; trying again", pos[0], pos[1], pos[2]);
        }
    }

    // Keep it: the arena's first Majini blinded.
    if (mods->blind_seconds > 0.0 && !paused) DriveFlareBlind(now, mods->blind_seconds);
}

double FlareRingIdleSince() { return g_flare.key != ~0ull ? g_flare.clockAt : -1.0; }

// A time statue broke (OpenChests): the crate's, by whoever broke it ("Break it open"; a shot from afar too). False: another.
bool FlareCrateBroken(std::uintptr_t unit, const float pos[3]) {
    if (!g_flare.crateStood) return false;
    const bool same = (unit != 0 && unit == g_flare.crateUnit) || FlareMeters(pos, g_flare.crateSpot) <= 0.2f;
    if (!same) return false;
    g_flare.crateUnit = 0;
    g_flare.crateStood = false;
    g_flare.crateTaken = true;
    const bool taken = g->run->TakeStopCrate();
    RM_LOGI("flare: the crate is broken open%s; its pick comes after the reward", taken ? "" : " (the run had it taken already)");
    g->notice = "CRATE TAKEN   ITS PICK COMES AFTER YOUR REWARD";
    g->noticeUntil = Now() + 4.0;
    return true;
}

// The arena's card (contract_card.h's, drawn as a stop's rule is): the hold's clock, or the crate's place and guard; each
// player's own distance in split screen.
std::array<std::optional<contract::Card>, 2> FlareCards(const rm::RunController& run) {
    std::array<std::optional<contract::Card>, 2> cards;
    const rm::StopArenaMods* mods = run.ArenaStopMods();
    if (mods == nullptr || g_flare.key == ~0ull) return cards;
    const bool hold = mods->hold_seconds > 0.0 && run.HoldRing().has_value();
    const bool crate = mods->crate && (g_flare.cratePlaceAt > 0.0 || g_flare.crateStood || g_flare.crateTaken);
    if (!hold && !crate) return cards;
    const rm::StopDef* stop = mods->fight_stop.empty() ? nullptr : g->content->stops().Find(mods->fight_stop);
    const std::string title = stop != nullptr ? stop->title : std::string();
    // An elite near the crate guards it (the one that spawned on it, or another that came by).
    bool guarded = false;
    if (crate && g_flare.crateStood) {
        for (const auto& [unit, e] : g_elites) {
            if (e.dead || e.remote) continue;
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->hp <= 0) continue;
            float at[3] = {};
            UnitPosition(unit, at);
            if (FlareMeters(at, g_flare.crateSpot) * 100.0f <= kFlareGuardReach) guarded = true;
        }
    }
    for (std::size_t seat = 0; seat < cards.size(); ++seat) {
        if (seat > 0 && run.SeatCount() < 2) break;
        if (hold) {
            cards[seat] = flare::HoldCard(title, run.HeldSeconds(), mods->hold_seconds, g_flare.someoneIn);
            continue;
        }
        const flare::Crate state = g_flare.crateTaken ? flare::Crate::Taken : g_flare.crateStood ? flare::Crate::Standing : flare::Crate::Coming;
        float meters = 0.0f;
        if (const std::uintptr_t player = engine::HumanPlayerInSlot(static_cast<int>(seat))) {
            float p[3] = {};
            UnitPosition(player, p);
            meters = FlareMeters(p, g_flare.crateSpot);
        }
        cards[seat] = flare::CrateCard(title, state, meters, guarded);
    }
    return cards;
}

// The stage's end: the hold's ring held or not, the crate taken or left.
void AddFlareLine(nativemenu::StageClear& sc, const rm::ArenaResult& r) {
    if (r.hold_seconds <= 0.0 && !r.crate) return;
    if (r.hold_seconds > 0.0) sc.did.push_back(flare::HoldLine(r.stop_title, r.held, r.hold_seconds));
    const bool lost = r.crate && !r.crate_taken && g_flareCrateLostArena == r.arena;
    if (r.crate) sc.did.push_back(flare::CrateLine("", r.crate_taken, !lost));
    static std::uint32_t logged = 0;
    if (logged != sc.id) {
        logged = sc.id;
        RM_LOGI("flare: at the stage's end, arena %d: %s%s", r.arena,
                r.hold_seconds > 0.0 ? (r.held >= r.hold_seconds ? "the ring held, the crate's pick next" : "the ring not held, no crate")
                                     : "",
                r.crate ? (r.crate_taken ? "the crate taken" : lost ? "the crate never stood" : "the crate left") : "");
    }
}
