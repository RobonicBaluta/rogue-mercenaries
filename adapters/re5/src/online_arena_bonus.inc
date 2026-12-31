// Bonus Time's hourglasses in an online arena (the Hourglasses online workshop, 2026-12-17; online_bonus.h has the messages
// and the rules). Called on the game thread with the run mutex, beside the chests. The host's run draws where they stand,
// answers who was first and keeps the card; each PC makes and takes away its own copies of the hourglasses, tells what its own
// player did and shows the card. Every step logs a line beginning "online bonus:".
struct OnlineArenaBonus {
    using Outcome = online_bonus::Outcome;
    using Phase = online_bonus::CardPhase;
    std::uint64_t epoch = 0;
    int generation = -1, stage = 0;
    bool host = false, drawn = false;
    std::uintptr_t owner = 0;
    online_bonus::HostSide hostSide;
    online_bonus::GuestSide guestSide;
    std::array<online_bonus::GuestTaunts, 4> guestTaunts{};
    std::array<std::optional<online_bonus::Report>, 4> reports{};
    struct Answer { std::uint32_t pickup = 0; online_bonus::Outcome outcome = online_bonus::Outcome::None; };
    std::array<Answer, 4> answers{};
    online_bonus::State shown{};  // what this PC shows: the host's own, or the newest the guest heard
    double heardAt = 0.0;         // when its clock was right (online_bonus::HeardAt)
    struct Glass {                // this PC's copy of one
        bool stands = false;
        int tries = 0;
        double next = 0.0;
        double goneAt = -1.0;  // known to be taken since
    };
    std::array<Glass, online_bonus::kMaxSites> glasses{};
    // Those this PC's player took: the game's own pickup plays, then each is looked after too. By place: one of the map's own
    // is no site of the state yet when it is taken.
    std::vector<online_bonus::Position> taken;
    [[nodiscard]] bool Mine(const online_bonus::Position& at) const {
        return std::any_of(taken.begin(), taken.end(), [&](const auto& t) { return online_bonus::SamePlace(t, at); });
    }
    std::array<std::string, 4> lastAction;            // each player's, for a taunt starting (the guest keeps its own in [0])
    double grenadeAt[4] = {-100.0, -100.0, -100.0, -100.0};           // the host: when each last had a grenade in hand
    double bombAt[4] = {-100.0, -100.0, -100.0, -100.0};              // and a proximity bomb
    std::array<std::uint16_t, 4> guestHeld{};                      // and what the guest's player holds, as its own PC says
    double nextSend = 0.0, nextHands = 0.0;
    int announced = 0, ended = 0;  // the last card said to have started, and to have ended
    bool counted = false;          // Hourglass Hunter counts this map for this player

    static const rm::BonusTimeConfig& Config() { return g->content->missions().bonus_time; }
    static bool IsGrenade(std::uint32_t item) { return item >= 0x0106 && item <= 0x0108; }
    void NoteInHand(int seat, std::uint32_t item, double now) {
        if (IsGrenade(item)) grenadeAt[seat] = now;
        if (item == 0x010A) bombAt[seat] = now;
    }
    static std::uint16_t HeldItem() {
        const std::uintptr_t slot = EquippedGunSlot();
        return slot ? static_cast<std::uint16_t>(ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0)) : std::uint16_t{0};
    }
    [[nodiscard]] int Seat() const { return host ? 0 : std::max(1, netprobe::CurrentGroup().localRunSeat); }
    static double HpShare(std::uintptr_t unit) {
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        return hp && hp->max > 0 ? static_cast<double>(hp->hp) / hp->max : 1.0;
    }
    static std::uintptr_t Actor(int seat) { return g_onlineStageCombat.context.actors[static_cast<std::size_t>(seat)].object; }

    void Clear(bool retire) {
        if (retire && generation == g->matchGeneration && g->match.inMatch) {
            for (std::size_t i = 0; i < shown.siteCount; ++i) {
                if (glasses[i].stands) (void)world::RetireHourglasses(shown.sites[i].at);
            }
        }
        if (epoch) {
            g_hourglasses.clear();
            Facts(false, 0.0);
        }
        *this = {};
    }

    // The leg shots and the taunts are watched while a card runs (as DriveMissions does offline): the host's.
    static void Facts(bool open, double now) {
        g_missionFacts = open;
        if (open) {
            WatchLegHits(now);
        } else {
            g_legWatches.clear();
            g_kneeAt.clear();
        }
    }

    // An elite or a big one on the field (a Big Game card can be finished), as offline's BigEnemyAlive.
    static bool BigAlive() {
        const auto& combat = g_onlineStageCombat;
        if (!combat.tracker) return false;
        const int bigHp = g->content->economy().style.big_hp;
        for (const auto& [unit, enemy] : combat.tracker->live()) {
            if (combat.eliteTickets.count(enemy.ticket)) return true;
            if (const auto hp = engine::ReadHp(unit); hp && hp->hp > 0 && hp->max >= bigHp) return true;
        }
        return false;
    }

    // The arena's own boss or its champion, as offline's BonusBossNow: out and its health set, not down nor in its pause.
    static std::uintptr_t BossUnit() { return g_onlineStageCombat.boss.unit ? g_onlineStageCombat.boss.unit : g_onlineStageCombat.championUnit; }
    static rm::RunController::BonusBoss BossNow(const rm::RunController& run, double now) {
        rm::RunController::BonusBoss boss;
        const std::uintptr_t unit = BossUnit();
        const double spawnedAt = g_onlineStageCombat.boss.unit ? g_onlineStageCombat.boss.spawnedAt : g_onlineStageCombat.championSpawnedAt;
        if (!unit || now - spawnedAt < 3.0 || run.ChampionGuardsLeft() >= 0) return boss;
        boss.down = BossIsDown(unit);
        boss.held = boss.down || run.ChampionPaused(now);
        if (boss.down) return boss;
        const auto hp = engine::ReadHp(unit);
        if (!hp || hp->max <= 0 || hp->hp <= 0) return boss;
        boss.here = true;
        boss.hp = hp->hp;
        boss.hp_max = hp->max;
        return boss;
    }

    // The host's draw, once an arena: where they stand here is where both PCs stand them.
    bool Draw(online_run::HostSession& session) {
        std::vector<online_bonus::Position> spots;
        std::size_t wanted = 0;
        const bool ran = session.WithSeatRun(0, [&](rm::RunController& run) {
            if (!run.director() || run.director()->hourglasses().empty()) return;
            wanted = run.director()->hourglasses().size();
            std::vector<std::array<double, 3>> arrivals;
            if (!run.director()->map().start) {  // the game puts the players at one of its entrances: drawn away from both
                for (int seat = 0; seat < session.Seats(); ++seat) {
                    if (!Actor(seat)) continue;
                    float at[3] = {};
                    UnitPosition(Actor(seat), at);
                    arrivals.push_back({at[0], at[1], at[2]});
                }
            }
            for (const GlassSpot& s : HourglassStands(run, arrivals)) spots.push_back({s.spot[0], s.stand.y, s.spot[2]});
        });
        if (!ran) return false;
        drawn = true;
        hostSide.Place(spots);
        RM_LOGI("online bonus: host: epoch=%llu, %zu of %zu hourglasses drawn for both PCs (stage %d%s)", static_cast<unsigned long long>(epoch),
                spots.size(), wanted, stage, wanted == 0 ? ": the map's own, if any" : "");
        return true;
    }

    // `seat`'s player took the one at `at`.
    Outcome Take(online_run::HostSession& session, int seat, const online_bonus::Position& at, bool grenades, bool active, double now) {
        Outcome outcome = Outcome::Over;
        const bool ran = active && session.WithSeatRun(seat, [&](rm::RunController& run) {
            rm::MissionContext ctx;
            ctx.big_alive = BigAlive();
            ctx.hp_fraction = HpShare(Actor(seat));
            const auto boss = BossNow(run, now);
            ctx.boss_here = boss.here && !boss.held;
            if (boss.here) ctx.boss_hp = boss.hp / boss.hp_max;
            ctx.grenades = grenades;
            outcome = hostSide.PickUp(run, at, ctx, now);
        });
        if (!ran && !hostSide.Claim(at)) outcome = Outcome::Taken;
        RM_LOGI("online bonus: host: player %d took the hourglass at %.0f %.0f %.0f: %s", seat + 1, at[0], at[1], at[2], OutcomeText(outcome));
        return outcome;
    }

    static const char* OutcomeText(Outcome o) {
        switch (o) {
            case Outcome::Started: return "its card starts";
            case Outcome::Waits: return "its card waits for the one under way";
            case Outcome::WaitsForBoss: return "its card waits for the boss";
            case Outcome::Taken: return "the other player had it first";
            case Outcome::NoCard: return "no card can be finished now";
            case Outcome::Over: return "the arena is over";
            default: return "nothing";
        }
    }
    // What it brought this PC's player; a card that starts or waits shows on the HUD.
    static void Notice(Outcome o, double now) {
        if (o == Outcome::WaitsForBoss) OnlinePickupNotice("Bonus Time starts with the boss", now);
        else if (o == Outcome::Taken) OnlinePickupNotice("Your partner took that one first", now);
        else if (o == Outcome::NoCard) OnlinePickupNotice("Too few enemies left for a Bonus Time card", now);
        else if (o == Outcome::Over) OnlinePickupNotice("No Bonus Time card: the fight is over", now);
    }

    // The host: a taunt of either player's, for the cards that ask one.
    void Taunts(online_run::HostSession& session, double now) {
        for (int seat = 0; seat < session.Seats(); ++seat) {
            const auto unit = Actor(seat);
            if (!unit) continue;
            const std::string action = engine::CurrentActionName(unit);
            auto& last = lastAction[static_cast<std::size_t>(seat)];
            bool taunts = action == "cPlAction_pl_act_provoke" && last != action;
            last = action;
            const char* how = "";
            if (seat > 0) {
                const auto& report = reports[seat];
                // Their copy plays it here and their own PC says so: one taunt, whichever comes first.
                const bool seen = taunts && guestTaunts[seat].Seen(now);
                const bool told = report && guestTaunts[seat].Told(report->taunts, now);
                taunts = seen || told;
                how = seen ? " (seen here)" : " (its own PC's word)";
            }
            if (!taunts) continue;
            const double boss = MetersFromBoss(unit, BossUnit());
            double partner = -1.0;
            for (int i = 0; i < session.Seats(); ++i) {
                const auto other = Actor(i);
                if (seat == i || !other) continue;
                float a[3], b[3];
                UnitPosition(unit, a);
                UnitPosition(other, b);
                const double distance = std::hypot(a[0] - b[0], a[2] - b[2]) / 100.0;
                if (partner < 0 || distance < partner) partner = distance;
            }
            RM_LOGI("online bonus: host: player %d taunts%s, %.1f m from the partner, %.1f m from the boss (-1: none)", seat + 1, how, partner, boss);
            // A live enemy near: the chain kept (the Taunts workshop's qp-effect; the host's runs, as the HUD shows both).
            float at[3];
            UnitPosition(unit, at);
            const float enemy = NearestEnemyMeters(at);
            bool kept = false;
            session.WithSeatRun(seat, [&](rm::RunController& run) {
                run.NoteTaunt(now, boss, partner);
                kept = run.TauntNear(now, enemy);
            });
            if (kept) RM_LOGI("online bonus: host: player %d's taunt %.1f m from an enemy keeps the chain", seat + 1, enemy);
        }
    }

    void Host(online_run::HostSession& session, const std::vector<online_bonus::Position>& pickups, bool active, double now) {
        bool changed = !pickups.empty();
        NoteInHand(0, HeldItem(), now);
        for (int seat = 1; seat < session.Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            auto& report = reports[seat];
            report = netprobe::LatestBonusReport(epoch);
            if (!report) continue;
            guestHeld[seat] = report->held;
            NoteInHand(seat, guestHeld[seat], now);
        }
        if (!drawn && active && Draw(session)) changed = true;
        for (const auto& at : pickups) Notice(Take(session, 0, at, CarriesGrenade(), active, now), now);
        for (int seat = 1; seat < session.Seats(); ++seat) {
            const auto& report = reports[seat];
            if (!report || report->epoch != epoch || report->pickup <= answers[seat].pickup) continue;
            answers[seat] = {report->pickup, Take(session, seat, report->at, report->grenades, active, now)};
            changed = true;
        }
        if (active) {
            Taunts(session, now);
            session.WithSeatRun(0, [&](rm::RunController& run) {
                auto boss = BossNow(run, now);
                // A card waiting for the boss or for the one under way: what the player it is for carries, their health.
                if (const int waits = run.BonusNextSeat(); waits >= 0 && waits < session.Seats()) {
                    const auto& report = reports[waits];
                    boss.grenades = waits == 0 ? CarriesGrenade() : report && report->grenades;
                    boss.big_alive = BigAlive();
                    boss.hp_fraction = HpShare(Actor(waits));
                }
                run.BonusTick(now, boss);
            });
        }
        if (session.active()) {
            changed = hostSide.Read(*session.controller(), g->content->missions(), now) || changed;
            heardAt = now;
        }
        const bool open = hostSide.state().card.phase == Phase::Open;
        Facts(active && open, now);
        if (changed || now >= nextSend) {
            nextSend = now + (open ? 0.5 : 1.0);
            auto update = hostSide.Next();
            for (int seat = 1; seat < session.Seats(); ++seat) {
                netprobe::PeerScope select(seat - 1);
                update.acknowledged = answers[seat].pickup;
                update.outcome = answers[seat].outcome;
                netprobe::SendBonusState(update);
            }
        }
        Follow(hostSide.state(), now);
        shown = hostSide.state();
    }

    void Guest(const std::vector<online_bonus::Position>& pickups, double now) {
        for (const auto& at : pickups) {
            RM_LOGI("online bonus: guest: took the hourglass at %.0f %.0f %.0f; asked the host", at[0], at[1], at[2]);
            guestSide.PickedUp(at);
        }
        const std::string action = engine::CurrentActionName(owner);
        if (action == "cPlAction_pl_act_provoke" && lastAction[0] != action) guestSide.Taunted();
        lastAction[0] = action;
        if (now >= nextHands) {
            nextHands = now + 0.1;
            guestSide.Holds(HeldItem(), CarriesGrenade());
        }
        if (const auto state = netprobe::LatestBonusState(epoch); state && state->revision != shown.revision) {
            heardAt = online_bonus::HeardAt(shown, heardAt, *state, now);
            Follow(*state, now);
            shown = *state;
        }
        if (const auto outcome = guestSide.Heard(shown)) {
            RM_LOGI("online bonus: guest: the host's answer: %s", OutcomeText(*outcome));
            Notice(*outcome, now);
        }
        if (const auto report = guestSide.Next(now)) netprobe::SendBonusReport(*report);
    }

    // The card's start and end, said and counted on both PCs.
    void Follow(const online_bonus::State& s, double now) {
        const online_bonus::Card& c = s.card;
        const auto& missions = g->content->missions().missions;
        const std::uint8_t waited = std::exchange(waiting, s.next && s.nextOwner != Seat() ? s.next : std::uint8_t{0});
        if (c.phase == Phase::None || !c.mission || c.mission > missions.size()) return;
        const std::string& name = missions[c.mission - 1u].name;
        const char* side = host ? "host" : "guest";
        if (netprobe::GroupSize() >= 3 && c.contributor && (shown.card.serial != c.serial || shown.card.progress != c.progress)) {
            RM_LOGI("online bonus: %s: %s %d/%d P%d helper P%d", side, name.c_str(), c.progress, c.target, c.contributor, c.helper);
            if (c.helper) OnlinePickupNotice("P" + std::to_string(c.helper) + " helped P" + std::to_string(c.contributor) + " finish", now);
        }
        if (c.serial != announced) {
            announced = c.serial;
            RM_LOGI("online bonus: %s: player %d's card %s (%d), %.0f s", side, c.owner + 1, name.c_str(), c.target, c.length / 10.0);
            if (c.phase == Phase::Open && c.owner != Seat()) {
                if (netprobe::GroupSize() >= 3) OnlinePickupNotice("P" + std::to_string(c.owner + 1) + " started " + name, now);
                else OnlinePickupNotice((waited == c.mission ? "Your partner's card started: " : "Your partner started a card: ") + name, now);
            }
        }
        if (c.phase == Phase::Open || ended == c.serial) return;
        ended = c.serial;
        if (c.phase == Phase::Done) {
            if (netprobe::GroupSize() >= 3)
                RM_LOGI("online bonus: %s: %s done: team %u Naira, %d seats, picker P%d", side, name.c_str(), c.naira,
                        netprobe::GroupSize(), c.owner + 1);
            else RM_LOGI("online bonus: %s: %s done: +%u Naira for both, the next reward a rarity better for both", side, name.c_str(), c.naira);
            Count();
        } else {
            RM_LOGI("online bonus: %s: %s missed (%d of %d)", side, name.c_str(), c.progress, c.target);
        }
    }
    std::uint8_t waiting = 0;  // the partner's card that waits (State::next)

    // Hourglass Hunter (the achievement): a card done here counts for both players, each in their own profile.
    void Count() {
        if (std::exchange(counted, true)) return;
        // Listed with the run's achievements since 2026-12-28 (its next stage clear's, its run end's).
        g->run->RecordOnlineBonusMap(stage, g_onlineStageStartup && g_onlineStageStartup->startAt <= 1 ? g_onlineStageStartup->firstEpoch : 0);
    }

    // This PC's copies: the mod's own made where the host says, and any that was taken gone here too.
    void Glasses(bool active, double now) {
        for (std::size_t i = 0; i < shown.siteCount; ++i) {
            const online_bonus::Site& site = shown.sites[i];
            Glass& glass = glasses[i];
            if (site.taken) {
                if (glass.goneAt < 0.0) glass.goneAt = now + (Mine(site.at) ? 2.0 : 0.0);
                if (now < glass.goneAt || now > glass.goneAt + 3.0 || now < glass.next) continue;
                glass.next = now + 0.25;
                if (const int gone = world::RetireHourglasses(site.at); gone > 0) {
                    glass.stands = false;
                    RM_LOGI("online bonus: %s: the hourglass at %.0f %.0f %.0f is gone here too (%d)", host ? "host" : "guest", site.at[0], site.at[1],
                            site.at[2], gone);
                }
                continue;
            }
            if (!site.placed) continue;
            if (!active) {
                if (std::exchange(glass.stands, false)) (void)world::RetireHourglasses(site.at);
                continue;
            }
            if (glass.stands || Mine(site.at) || glass.tries >= 3 || now < glass.next) continue;
            ++glass.tries;
            glass.next = now + 1.0;
            GlassStand stand;
            stand.fits = true;
            stand.y = site.at[1];
            glass.stands = world::PlaceHourglass(site.at.data(), stand, true) != 0;
            if (!glass.stands) {
                RM_LOGW("online bonus: %s: no hourglass made at %.0f %.0f %.0f (try %d of 3)", host ? "host" : "guest", site.at[0], site.at[1],
                        site.at[2], glass.tries);
            }
        }
    }

    void Tick(OnlineExperimentalStartup& startup, bool active, double now) {
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        if (!Config().enabled || (startup.host && !session)) return;
        if (epoch != startup.epoch) {
            Clear(true);
            epoch = startup.epoch;
            generation = g->matchGeneration;
            stage = startup.stage;
            host = startup.host;
            owner = startup.owner;
            hostSide.Begin(epoch);
            guestSide.Begin(epoch);
            (void)world::TakeBonusPickups();  // of the match before
        }
        world::WatchBonusItem(static_cast<int>(Config().game_item));
        std::vector<online_bonus::Position> pickups;
        for (const world::BonusPickup& p : world::TakeBonusPickups()) {
            if (p.player != owner) continue;  // the partner's copy: its own PC tells
            pickups.push_back(p.at);
            taken.push_back(p.at);
        }
        if (host) {
            Host(*session, pickups, active, now);
        } else {
            Guest(pickups, now);
            // A card the clearing kill finished: the clear says so when its last state did not come.
            if (!active) {
                const auto ex = netprobe::GetArenaExchangeStatus();
                if (ex.hasSnapshot && ex.snapshot.epoch == epoch && ex.snapshot.result && ex.snapshot.result->bonus &&
                    ex.snapshot.result->bonus->done > 0) Count();
            }
        }
        Glasses(active, now);
        g_hourglasses.clear();
        if (active && Config().sign_meters > 0.0) g_hourglasses = world::Hourglasses(g->matchGeneration);
    }

    // The card for this PC's HUD while the arena runs.
    [[nodiscard]] std::optional<rm::RunController::MissionView> View(double now) const {
        if (!epoch || g->onlineWave.displayPhase != 1) return std::nullopt;
        return online_bonus::ViewOf(shown, g->content->missions(), heardAt, now);
    }

    // Whose a thrown grenade or a placed bomb of class `cls` is (the host), -1 nobody's (killcredit::ExplosiveSeat).
    [[nodiscard]] int Thrower(online_run::HostSession& session, std::string_view cls) const {
        unsigned mines = 0;
        for (int seat = 0; cls == "uWp0a" && seat < session.Seats(); ++seat) {
            session.WithSeatRun(seat, [&](rm::RunController& run) {
                const rm::SkinBuild& b = run.state().character.build;
                if (b.mine_damage > 0.0 || b.mine_blast_m > 0.0) mines |= 1u << seat;
            });
        }
        return killcredit::ExplosiveSeat(cls, grenadeAt, bombAt, mines);
    }
};
OnlineArenaBonus g_onlineBonus;

int OnlineGrenadeThrower(online_run::HostSession& session, std::string_view cls) {
    return g_onlineBonus.epoch ? g_onlineBonus.Thrower(session, cls) : -1;
}

// The gun in the guest's hands as its own PC says (the host's copy of them often has none, or its costume's own).
const rm::WeaponBaseDef* OnlineGuestGun(int seat) {
    if (!g_onlineBonus.epoch || seat < 1 || seat >= 4) return nullptr;
    const auto held = g_onlineBonus.guestHeld[seat];
    return held ? WeaponForItem(held) : nullptr;
}

// What the host sees of the guest's kill for the Bonus Time card (rm::KillEvent::card), as NativeKillEvent has the host's own.
std::optional<rm::KillEvent::CardFacts> OnlineCardFacts(const EnemyHitResult& hit, bool melee, double now) {
    const int seat = g_onlineStageCombat.context.SeatFor(hit.attacker);
    if (!g_onlineBonus.epoch || !g_onlineBonus.host || seat <= 0) return std::nullopt;
    rm::KillEvent::CardFacts f;
    f.seat = seat;
    f.melee = melee;
    f.headshot = !melee && hit.part == re5::off::kPartKindHead;
    f.from_behind = melee && (BackMove(engine::CurrentActionName(hit.attacker)) || FacingAway(hit.enemy, hit.attacker));
    f.knee = melee && KneeShot(hit.enemy, now);
    if (!melee) {
        if (const rm::WeaponBaseDef* gun = OnlineGuestGun(seat)) f.weapon_id = gun->id;
        else if (OnlineArenaBonus::IsGrenade(g_onlineBonus.guestHeld[seat]) || now - g_onlineBonus.grenadeAt[seat] <= kGrenadeKillWindow) f.grenade = true;
        else f.weapon_id = EquippedWeaponBaseIdOf(hit.attacker);
    }
    f.hp_fraction = OnlineArenaBonus::HpShare(hit.attacker);
    return f;
}
