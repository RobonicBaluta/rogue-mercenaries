// ---- The Signal Flare online (online_flare.h; 2026-12-22, card E, "Online: the rest of the run") ------------------------------
// Each PC's part, from the heartbeat's stop block (kFlare), this PC's own on the host:
// - a hold: the ring at its spot and its flare's burn on both PCs; the host's PC sees who stands in it (its own player or the
//   partner's on its PC) and runs the run's clock (HostSession::NoteRing); the card and the top line say the host's clock;
// - the crate: the host's statue lands a moment after the arena starts (online_flare::HostCrate), the guest's once the host's
//   stands; whoever breaks theirs takes it for both (the host's run at once, the guest's through its supply message), and each
//   PC takes its statue away once it is taken;
// - the blinding: the host's PC flashes the Majini it makes in the arena's first seconds as solo's DriveFlareBlind does (their
//   stun reaches the guest's copies through the game); the guest's notice when the host says some were.
// Logged at the arena's start, each change of who is in the ring (once in 3 s), every 15 s held, the crate's landing, break
// and end, the blinding's count. Included by mod.cpp after signal_flare_drive.inc.

struct OnlineFlareState {
    std::uint64_t epoch = 0;
    int generation = -1;
    std::optional<flare::Ring> ring;
    bool someoneIn = false;
    bool hold = false;
    double clockAt = -1.0;  // the host's: when someone last stood in the ring (the arena's start before), for END THIS ARENA
    double lastAt = -1.0;  // the host's last frame (the hold's step)
    double burnAt = 0.0;
    bool burnLogged = false;
    double inLoggedAt = -100.0;
    int heldLogged = 0;
    // The crate.
    online_flare::HostCrate host;
    std::optional<std::array<double, 3>> crateSpot;
    std::uintptr_t statue = 0;  // this PC's statue of it
    int guestTries = 0;
    double guestTryAt = 0.0;
    bool brokenHere = false;  // this PC's player broke it open (the guest says so in its supply message)
    online_flare::Crate state = online_flare::Crate::Coming;
    bool told = false;  // the arena's start logged
    // The blinding.
    bool blindNoticed = false;
};
OnlineFlareState g_onlineFlare;

namespace {
void RetireOnlineFlareStatue(const char* why) {
    auto& f = g_onlineFlare;
    if (!f.statue || !f.crateSpot) {
        f.statue = 0;
        return;
    }
    if (g->match.inMatch && f.generation == g->matchGeneration) {
        const float pos[3] = {static_cast<float>((*f.crateSpot)[0]), static_cast<float>((*f.crateSpot)[1]), static_cast<float>((*f.crateSpot)[2])};
        const bool gone = world::RetireChest(f.statue, pos);
        RM_LOGI("flare: online %s: the crate's statue %s (%s)", g->onlineWave.isHost ? "host" : "guest", gone ? "is taken away" : "was already gone", why);
    }
    f.statue = 0;
}
}  // namespace

void DriveOnlineFlare(double now) {
    auto& f = g_onlineFlare;
    const auto& wave = g->onlineWave;
    const auto hud = OnlineCombatHud();  // an arena runs and its heartbeat came (this PC's own on the host)
    const netprobe::ArenaStop* st = hud && hud->stop && hud->stop->contract == netprobe::ArenaStop::kFlare ? &*hud->stop : nullptr;
    const std::uint64_t epoch = st && g_onlineStageStartup && !g->disabled.load() ? g_onlineStageStartup->epoch : 0;
    if (epoch != f.epoch) {
        RetireOnlineFlareStatue(epoch ? "a new arena" : "the arena is over");
        f = OnlineFlareState{};
        f.epoch = epoch;
        f.generation = g->matchGeneration;
        if (epoch) {
            // DriveFlareBlind's marks are solo's g_flare's: a new arena starts them again (solo's own reset never comes online).
            g_flare.firstEnemyAt = -1.0;
            g_flare.blind.clear();
            g_flare.blinded = 0;
            g_flare.blindNoticed = true;  // the notice is this drive's (OnlinePickupNotice), not solo's top line
            g_flare.blindLogged = false;
        }
    }
    if (!epoch) return;
    const char* side = wave.isHost ? "host" : "guest";
    const rm::MapDef* map = g->content->FindMapByStage(g_onlineStageStartup->stage);
    auto* session = wave.isHost ? OnlineHostSpecialsSession() : nullptr;
    const std::string title = online_flare::Title(g->content->stops());

    // ---- the hold ----
    if (st->fight == netprobe::ArenaStop::kHold) {
        if (!f.told) {
            f.told = true;
            f.hold = true;
            f.clockAt = now;
            // The host's ring is its run's own; the guest's the stop block's spot on its own map.
            const auto runRing = session && session->controller() ? session->controller()->HoldRing() : std::nullopt;
            const auto at = runRing ? runRing : map ? online_flare::SpotAt(*map, st->contractTarget) : std::nullopt;
            if (at) {
                flare::Ring r;
                r.at = {static_cast<float>((*at)[0]), static_cast<float>((*at)[1]), static_cast<float>((*at)[2])};
                r.radius = static_cast<float>(online_flare::RingRadius(g->content->stops()));
                f.ring = r;
            }
            RM_LOGI("flare: online %s: arena epoch=%llu: hold the ring%s for %u s; the clock runs while any surviving player stands in it, on "
                    "the host's PC",
                    side, static_cast<unsigned long long>(epoch),
                    f.ring ? Fmt(" at %.0f %.0f %.0f (spot %u)", f.ring->at[0], f.ring->at[1], f.ring->at[2], static_cast<unsigned>(st->contractTarget)).c_str()
                           : " (no ring known here: the clock runs by itself)",
                    static_cast<unsigned>(st->timeLimit));
            OnlinePickupNotice("HOLD THE FLARES RING   " + flare::Clock(st->timeLimit), now);
        }
        bool in = st->contractCount == 1;
        if (session && f.ring) {
            const auto& combat = g_onlineStageCombat;
            in = online_flare::HeldByTeam(session->Seats(), combat.falls.mask, [&](int seat) {
                const auto player = combat.context.actors[seat].object;
                const auto hp = player ? engine::ReadHp(player) : std::nullopt;
                if (!hp || hp->hp <= 0) return false;
                float p[3] = {};
                UnitPosition(player, p);
                return flare::InRing(*f.ring, p);
            });
            const double dt = f.lastAt >= 0.0 ? now - f.lastAt : 0.0;
            f.lastAt = now;
            if (in) f.clockAt = now;
            session->NoteRing(in, flare::HoldStep(dt, in));
            const double held = session->controller()->HeldSeconds();
            const int held15 = static_cast<int>(held / 15.0);
            if (held15 > f.heldLogged) {
                f.heldLogged = held15;
                RM_LOGI("flare: online host: %.0f of %u s held", held, static_cast<unsigned>(st->timeLimit));
            }
        }
        if (in != f.someoneIn) {
            f.someoneIn = in;
            if (now - f.inLoggedAt > 3.0) {
                f.inLoggedAt = now;
                RM_LOGI("flare: online %s: %s the ring, %.1f s left", side, in ? "someone in" : "nobody in", st->timeLeftTenths / 10.0);
            }
        }
        // The flare burning at its middle, on each PC.
        if (f.ring && now >= f.burnAt && engine::Caps().effectsAt) {
            f.burnAt = now + kFlareBurnEvery;
            const float at[3] = {f.ring->at[0], f.ring->at[1] + 20.0f, f.ring->at[2]};
            std::string shown;
            for (const std::string& path : Alternatives(kFlareBurnLook)) {
                if (!LooksStoppable()) break;
                if (const std::uint32_t id = engine::StartEffectAt(path.c_str(), at, 1.0f)) {
                    StopLookAt(id, now + kFlareBurnEvery + 0.3);
                    shown = path;
                    break;
                }
            }
            if (!f.burnLogged) {
                f.burnLogged = true;
                RM_LOGI("flare: online %s: its burn %s", side, shown.empty() ? "is not in memory (the ring alone)" : ("plays: " + shown).c_str());
            }
        }
        return;
    }

    // ---- the crate ----
    if (st->contractTarget > 0) {
        if (!f.told) {
            f.told = true;
            f.crateSpot = map ? online_flare::SpotAt(*map, st->contractTarget) : std::nullopt;
            if (wave.isHost) (void)f.host.At(epoch, now);
            if (f.crateSpot)
                RM_LOGI("flare: online %s: arena epoch=%llu: the crate comes down at %.0f %.0f %.0f (spot %u)%s", side,
                        static_cast<unsigned long long>(epoch), (*f.crateSpot)[0], (*f.crateSpot)[1], (*f.crateSpot)[2],
                        static_cast<unsigned>(st->contractTarget), wave.isHost ? Fmt(" in %.0f s", online_flare::kLandSeconds).c_str() : ", once the host's stands");
            else
                RM_LOGW("flare: online %s: arena epoch=%llu: the crate's spot %u is not on this PC's map %d", side,
                        static_cast<unsigned long long>(epoch), static_cast<unsigned>(st->contractTarget), g_onlineStageStartup->stage);
        }
        if (!f.crateSpot) return;
        const float pos[3] = {static_cast<float>((*f.crateSpot)[0]), static_cast<float>((*f.crateSpot)[1]), static_cast<float>((*f.crateSpot)[2])};
        const online_flare::Crate state =
            session ? session->FlareCrate() : static_cast<online_flare::Crate>(std::min<int>(st->contractCount, online_flare::kMostCrate));
        if (state != f.state) {
            RM_LOGI("flare: online %s: the crate %s", side,
                    state == online_flare::Crate::Standing ? "stands" : state == online_flare::Crate::Taken ? "is taken: each player's pick after their reward"
                    : state == online_flare::Crate::Lost ? "never stood: none this arena" : "is coming down");
            if (state == online_flare::Crate::Standing) OnlinePickupNotice("THE CRATE IS DOWN   BREAK IT OPEN", now);
            // Taken: the host's run says so (a guest's break at the arena's last moment can come too late to count).
            if (state == online_flare::Crate::Taken)
                OnlinePickupNotice(f.brokenHere ? "CRATE TAKEN   ITS PICK COMES AFTER YOUR REWARD" : "YOUR PARTNER TOOK THE CRATE   ITS PICK AFTER YOUR REWARD", now);
            f.state = state;
        }
        if (state == online_flare::Crate::Taken || state == online_flare::Crate::Lost) {
            RetireOnlineFlareStatue(state == online_flare::Crate::Taken ? "taken" : "lost");
            return;
        }
        if (session) {
            // The host's statue: it lands, or the crate is lost after the last try (HostSession::NoteFlareCrate).
            if (f.host.TryNow(now) && world::Available()) {
                f.statue = world::PlaceChest(pos, 30);
                f.host.Placed(f.statue != 0, now);
                if (f.statue) RM_LOGI("flare: online host: the crate is down at %.0f %.0f %.0f -> %08X", pos[0], pos[1], pos[2], static_cast<unsigned>(f.statue));
                else if (f.host.state == online_flare::Crate::Lost)
                    RM_LOGW("flare: online host: the crate never stood at %.0f %.0f %.0f (%d tries)", pos[0], pos[1], pos[2], f.host.failures);
                session->NoteFlareCrate(f.host.state);
            }
            return;
        }
        // The guest's statue, once the host's stands.
        if (online_flare::GuestStands(state) && !f.statue && !f.brokenHere && f.guestTries < online_flare::kTries && now >= f.guestTryAt &&
            world::Available()) {
            f.statue = world::PlaceChest(pos, 30);
            ++f.guestTries;
            f.guestTryAt = now + online_flare::kRetrySeconds;
            if (f.statue) RM_LOGI("flare: online guest: the crate stands here too -> %08X", static_cast<unsigned>(f.statue));
            else if (f.guestTries >= online_flare::kTries)
                RM_LOGW("flare: online guest: the crate's statue never stood here (%d tries): only the host's can be broken", f.guestTries);
        }
        return;
    }

    // ---- the blinding at the start ----
    if (session) {
        const auto* stop = session->ArenaStop();
        const double seconds = stop ? stop->blind_seconds : 0.0;
        if (!f.told) {
            f.told = true;
            RM_LOGI("flare: online host: arena epoch=%llu: every Majini out in its first %.0f s is blinded", static_cast<unsigned long long>(epoch), seconds);
        }
        if (seconds > 0.0) {
            DriveFlareBlind(now, seconds);
            session->NoteBlinded(g_flare.blinded);
        }
    } else if (!f.told) {
        f.told = true;
        RM_LOGI("flare: online guest: arena epoch=%llu: the host's PC blinds the Majini of the arena's first seconds", static_cast<unsigned long long>(epoch));
    }
    if (st->contractCount > 0 && !f.blindNoticed) {
        f.blindNoticed = true;
        OnlinePickupNotice("THE FLARE BLINDS THEM", now);
        RM_LOGI("flare: online %s: the first Majini blinded", side);
    }
}

// A time statue broke on this PC: the flare's crate, by this PC's player ("Break it open"; a shot from afar too). False: another.
bool OnlineFlareCrateBroken(std::uintptr_t unit, double now) {
    auto& f = g_onlineFlare;
    if (!unit || unit != f.statue || !f.epoch) return false;
    f.statue = 0;
    f.brokenHere = true;
    if (auto* session = g->onlineWave.isHost ? OnlineHostSpecialsSession() : nullptr) {
        const bool taken = session->TakeFlareCrate();
        RM_LOGI("flare: online host: the crate is broken open%s; each player's pick after their reward", taken ? "" : " (taken already)");
    } else {
        RM_LOGI("flare: online guest: the crate is broken open; the host's run takes it (with the next supply message)");
    }
    (void)now;  // the notice comes with the host's word (DriveOnlineFlare: Taken)
    return true;
}

// The guest broke its statue (its supply message): the host's run takes the crate for both.
void OnlineFlareGuestBroke(std::uint64_t epoch) {
    auto* session = OnlineHostSpecialsSession();
    if (!session || !epoch || epoch != g_onlineFlare.epoch || session->FlareCrate() == online_flare::Crate::Taken) return;
    const bool taken = session->TakeFlareCrate();
    RM_LOGI("flare: online host: the guest broke the crate open%s", taken ? "; each player's pick after their reward" : " (not there to take)");
}

bool OnlineFlareBrokenHere(std::uint64_t epoch) { return epoch && epoch == g_onlineFlare.epoch && g_onlineFlare.brokenHere; }

// The hold's ring on the host's PC: since when nobody stood in it (its clock stopped), as solo's FlareRingIdleSince for END THIS
// ARENA (online_run_card.inc); -1 outside a hold or on the guest's PC.
double OnlineFlareRingIdleSince() {
    const auto& f = g_onlineFlare;
    return f.epoch && f.hold && g->onlineWave.isHost ? f.clockAt : -1.0;
}
bool OnlineFlareHolding() { return g_onlineFlare.epoch && g_onlineFlare.hold; }

// A chest spot the flare keeps free of supply crates (online_supply_drive.inc's TakenSpots), as solo's director leaves it out of
// the arena's chests: the crate's spot while it is to come or stands, and the ring's middle.
bool OnlineFlareKeepsFree(const std::array<double, 3>& at) {
    const auto& f = g_onlineFlare;
    if (!f.epoch) return false;
    const auto within = [&](double x, double z) { return std::hypot(at[0] - x, at[2] - z) < 100.0; };
    if (f.crateSpot && (f.state == online_flare::Crate::Coming || f.state == online_flare::Crate::Standing) &&
        within((*f.crateSpot)[0], (*f.crateSpot)[2])) return true;
    return f.ring && within(f.ring->at[0], f.ring->at[2]);
}

// The arena's card on this PC (contract_card.h's, as solo's FlareCards): the hold's clock, or the crate's place and guard.
std::optional<contract::Card> OnlineFlareCard() {
    const auto& f = g_onlineFlare;
    const auto hud = OnlineCombatHud();
    const netprobe::ArenaStop* st = hud && hud->stop && hud->stop->contract == netprobe::ArenaStop::kFlare ? &*hud->stop : nullptr;
    if (!st || !f.epoch) return std::nullopt;
    const std::string title = online_flare::Title(g->content->stops());
    if (st->fight == netprobe::ArenaStop::kHold) {
        const double left = online_flare::ShownLeft(st->timeLeftTenths, f.someoneIn, Now() - g->onlineWave.hudReceivedAt);
        return flare::HoldCard(title, std::max(0.0, st->timeLimit - left), st->timeLimit, f.someoneIn);
    }
    if (st->contractTarget == 0 || !f.crateSpot) return std::nullopt;
    const auto state = online_flare::CardState(f.state);
    if (!state) return std::nullopt;
    bool guarded = false;
    if (*state == flare::Crate::Standing) {
        for (const auto& [unit, e] : g_elites) {
            if (e.dead) continue;
            const auto hp = engine::ReadHp(unit);
            if (!hp || hp->hp <= 0) continue;
            float at[3] = {};
            UnitPosition(unit, at);
            if (FlareMeters(at, *f.crateSpot) * 100.0f <= kFlareGuardReach) guarded = true;
        }
    }
    float meters = 0.0f;
    if (const std::uintptr_t player = engine::LocalPlayer()) {
        float p[3] = {};
        UnitPosition(player, p);
        meters = FlareMeters(p, *f.crateSpot);
    }
    return flare::CrateCard(title, *state, meters, guarded);
}

// What DrawSignalFlare draws online: the ring (and whether someone is in it) and the crate's marker while it stands.
struct OnlineFlareDraw {
    std::optional<flare::Ring> ring;
    bool someoneIn = false;
    std::optional<std::array<double, 3>> crate;
};
std::optional<OnlineFlareDraw> OnlineFlareToDraw() {
    const auto& f = g_onlineFlare;
    if (!f.epoch || !g->match.inMatch || f.generation != g->matchGeneration) return std::nullopt;
    OnlineFlareDraw d;
    d.ring = f.ring;
    d.someoneIn = f.someoneIn;
    if (f.statue && f.crateSpot && f.state == online_flare::Crate::Standing) d.crate = f.crateSpot;
    if (!d.ring && !d.crate) return std::nullopt;
    return d;
}
