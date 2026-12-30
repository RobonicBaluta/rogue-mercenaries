// What an online player's perks and outfit give them (2026-12-21, the "Online: the next steps" workshop: "the 29 perks and 7
// outfits that do less online than solo"; online_traits.h has the counting, netprobe::ArenaTraits the message). A kill is
// counted on the host, which is where what it pays is decided: the host's own player gets it at once, the guest's is counted on
// and goes out in the arena's heartbeat, and its PC gives it to its player. Each PC keeps its own player's stack sizes, drops,
// speed and scavenging (SpecialsRun: the host's seat 0, the guest's shadow). Every line begins "online perks:".

// The state of the run `run` (OnlineExperimentalStartup::sittingEpoch; another one starts afresh, what is set in the game for
// the one before stays known, to be put back).
OnlineTraitsState& OnlineTraitsOf(std::uint64_t run) {
    auto& t = g_onlineTraits;
    if (run != 0 && t.run != run) {
        const bool stacks = t.stacks, drops = t.drops;
        t = {};
        t.run = run;
        t.stacks = stacks;
        t.drops = drops;
    }
    return t;
}

std::optional<rm::SkinBuild> OnlineGuestBuild() {
    if (!g->onlineWave.isHost || !g_onlineStageStartup || !g_onlineStageStartup->bridge) return std::nullopt;
    auto* session = g_onlineStageStartup->bridge->Session();
    return session ? session->SeatBuild(netprobe::CurrentPeer() + 1) : std::nullopt;
}

// This PC's player's build: the host's seat of the session (between fights too), the guest's shadow's.
std::optional<rm::SkinBuild> OnlineOwnBuild() {
    if (!g_onlineStageStartup || !g_onlineStageStartup->bridge) return std::nullopt;
    if (g->onlineWave.isHost) {
        auto* session = g_onlineStageStartup->bridge->Session();
        return session ? session->SeatBuild(0) : std::nullopt;
    }
    const auto* shadow = OnlineGuestShadow(false);
    if (!shadow || !shadow->HasActiveRun()) return std::nullopt;
    return shadow->state().character.build;
}

// The SHOP's upgrades on this PC's player's gun, as the host's last view of the shop said (0 before one; the guest's shadow run
// has its guns as they came).
int OnlineGunSteps(std::uint32_t item) {
    if (!g_onlineStageStartup || !g_onlineStageStartup->firstEpoch || g_onlineGunLevels.run != g_onlineStageStartup->firstEpoch) return 0;
    const auto it = g_onlineGunLevels.steps.find(item);
    return it != g_onlineGunLevels.steps.end() ? it->second : 0;
}

// This PC's player's bag is theirs to change: the arena's fight is on (its start and the trip to the next one check every slot).
bool OnlineBagIsPlayers() {
    return OnlineArenaOwnsMatch() && g->onlineWave.displayPhase == 1 && !OnlineStartHoldsOwnGrid();
}

// `count` of `item` for this PC's player: into the bag as soon as it has room (DeliverOwedItems).
void OweOnlineItem(std::int64_t item, int count, const char* why) {
    const std::uint16_t id = start_items::DeliveredRecord(item);
    if (id == 0 || count <= 0) return;
    g_onlineTraits.owed.Add(id, count);
    g_onlineTraits.nextGive = 0.0;
    if (LevelLog("online_item")) RM_LOGI("online perks: %d of %04X for this player (%s)", count, id, why && *why ? why : "a kill");
}

// The items owed, through the chests' guarded grant (OnlineArenaChests::Grant): what has no room waits, across arenas too.
void DeliverOwedItems(double now) {
    auto& t = g_onlineTraits;
    if (!t.owed.Any() || now < t.nextGive || !engine::Caps().inventory || !g_onlineStageStartup) return;
    // A new arena's journal, and a new one when 64 deliveries filled it: every try has a number of its own.
    if (t.grantsEpoch != g_onlineStageStartup->epoch || t.grants.Full()) {
        t.grants = {};
        t.grantsEpoch = g_onlineStageStartup->epoch;
    }
    bool busy = false;
    t.owed.Deliver([&](std::uint16_t item, int count) {
        if (busy || t.grants.Full()) return 0;
        const auto got = g_onlineChests.Grant(++t.given, item, static_cast<std::uint32_t>(count), t.grants, "a perk's");
        if (!got) {
            busy = true;  // reloading, using an item, the grid unreadable: again in a moment
            return 0;
        }
        if (*got < 0) {
            RM_LOGW("online perks: %d of %04X given, but the bag could not be checked after", count, item);
            return count;
        }
        if (*got > 0 && LevelLog("online_item_in")) {
            RM_LOGI("online perks: %d of %d %04X in the bag%s", *got, count, item, *got < count ? " (the rest waits for room)" : "");
        } else if (*got == 0 && LevelLog("online_item_full")) {
            RM_LOGI("online perks: no room for %d of %04X: kept until there is", count, item);
        }
        return *got;
    });
    t.nextGive = now + (busy ? 0.25 : 2.0);
}

// The soldier's gift online (card E, 2026-12-22) and a stop's supply drop (Josh on the Radio, 2026-12-28), the host, once its arena
// has begun (HostSession::BeginNextArena, or Resume for a saved run going on at it; DriveOnlineTraits asks each tick,
// TakeArenaGifts hands each out once): a boss arena's items from a choice remembered, and the drop's spray and grenades, each
// player's own as solo's at its start: the host's player's through its own grant, the guest's in the heartbeat's items (its PC
// gives them as a kill's). The text is each PC's own (SayOnlineGift).
void OnlineGiveArenaGifts(online_run::HostSession& session, std::uint64_t run) {
    auto& t = OnlineTraitsOf(run);
    for (int seat = 0; seat < session.Seats(); ++seat) {
        t.earned[seat].At(run);
        for (const rm::ItemGrant& grant : session.TakeArenaGifts(seat)) {
            const char* what = grant.source == "stop_drop" ? "the supply drop" : "the soldier's gift";
            if (seat == 0) OweOnlineItem(grant.game_item, grant.count, what);
            else t.earned[seat].Item(start_items::DeliveredRecord(grant.game_item), grant.count);
            RM_LOGI("stop: online: host: %s: %d of %04X for the %s", what, grant.count, static_cast<unsigned>(grant.game_item & 0xFFFF),
                    seat == 0 ? "host's player" : "guest (in the heartbeat's items)");
        }
    }
}

// ... and its text on each PC, once an arena, when the heartbeat's stop block says the gift or the drop came (the gift's is
// stops.json's, the same file on both PCs; there is one gift).
void SayOnlineGift() {
    static std::uint64_t said = 0;
    const auto hud = OnlineCombatHud();
    if (!hud || !hud->stop || !(hud->stop->gift || hud->stop->drop) || !g_onlineStageStartup || g_onlineStageStartup->epoch == said) return;
    said = g_onlineStageStartup->epoch;
    const char* side = g->onlineWave.isHost ? "host" : "guest";
    if (hud->stop->drop) {
        g->toasts.Push("THE SUPPLY DROP IS HERE: IN EACH OF YOUR BAGS");
        RM_LOGI("stop: online: %s: the supply drop came with this arena", side);
    }
    const auto& gifts = g->content->stops().gifts;
    if (!hud->stop->gift || gifts.empty()) return;
    g->toasts.Push(Plain(gifts.front().text));
    RM_LOGI("stop: online: %s: %s", side, gifts.front().text.c_str());
}

// What a kill gives its player, as the host counts it (OnlineStageCombat::CountDeath): solo's refills, reload and items.
void OnlineKillPays(online_run::HostSession& session, std::uint64_t run, int seat, const rm::KillOutcome& result, double now) {
    auto& t = OnlineTraitsOf(run);
    t.earned[seat].At(run);
    for (const rm::ItemGrant& grant : session.TakeKillGrants(seat)) {
        if (seat == 0) {
            OweOnlineItem(grant.game_item, grant.count, grant.source.c_str());
        } else {
            t.earned[seat].Item(start_items::DeliveredRecord(grant.game_item), grant.count);
            if (LevelLog("online_guest_item")) {
                RM_LOGI("online perks: the guest's kill gives %d of %04X (%s)", grant.count, static_cast<unsigned>(grant.game_item & 0xFFFF),
                        grant.source.c_str());
            }
        }
    }
    if (seat == 0) {
        // (The arena's last kill: the run is past its fight, and the card has no build to be titled by.)
        rm::SkinBuild build;
        session.WithSeatRun(0, [&](rm::RunController& r) { build = r.state().character.build; });
        RefillHeldGun(result.refill_fraction, now, build);
        RefillHeldRounds(result.refill_rounds);
        ReloadHeldGunOnMelee(result.melee_reload);
        return;
    }
    if (result.refill_fraction > 0.0) t.earned[seat].Refill();
    if (result.melee_reload) t.earned[seat].Reload();
    if (result.refill_rounds > 0) {
        if (const rm::WeaponBaseDef* gun = OnlineGuestGun(seat); gun != nullptr && gun->game_item > 0) {
            for (int i = 0; i < std::min(result.refill_rounds, 99); ++i) NoteGuestRound(seat, static_cast<std::uint16_t>(gun->game_item));
        }
    }
}

// A kill's procs as the host applies them for its seat (OnlineStageCombat::CountDeath): all of them, but the guest's Bottomless
// refill, which is its own PC's gun: the heartbeat's reload (its PC fills the held gun's magazine, as a melee kill's reload does;
// desk next-things-for-online, G, 2026-12-28). The host's own refill stays a proc (ApplyProc: this PC's gun).
std::vector<rm::WeaponProc> OnlineKillProcs(online_run::HostSession& session, std::uint64_t run, int seat, const std::vector<rm::WeaponProc>& procs) {
    if (seat <= 0 || seat >= session.Seats()) return procs;
    std::vector<rm::WeaponProc> out;
    for (const rm::WeaponProc& p : procs) {
        if (p.kind != rm::ProcKind::Refill) {
            out.push_back(p);
            continue;
        }
        auto& t = OnlineTraitsOf(run);
        t.earned[seat].At(run);
        t.earned[seat].Reload();
        static int told = 0;
        if (told++ < 12) RM_LOGI("online guns: host: the guest's %s kill: its magazine refilled on its PC (the heartbeat's reload)", p.source.c_str());
    }
    return out;
}

netprobe::ArenaTraits OnlineTraitsForHeartbeat(online_run::HostSession& session, std::uint64_t run) {
    auto& t = OnlineTraitsOf(run);
    const int seat = netprobe::CurrentPeer() + 1;
    t.earned[seat].At(run);
    double speed = 0.0;
    bool charged = false;
    session.WithSeatRun(seat, [&](rm::RunController& r) {
        speed = r.state().stats.move_speed + r.CharmStats().move_speed;
        charged = r.Overcharged();
    });
    return t.earned[seat].Wire(speed, charged);
}

// The guest's speed: the host's word, and until it came the shadow's own build's.
double OnlineGuestSpeedBonus() {
    if (g_onlineTraits.speed) return *g_onlineTraits.speed;
    const rm::RunController& run = SpecialsRun();
    return run.HasActiveRun() ? run.state().stats.move_speed + run.CharmStats().move_speed : 0.0;
}

// The guest threw a flash grenade and its build does more with one: the host watches it (WatchFlash), as the enemies are its.
void QueueOnlineGuestFlash(const rm::SkinBuild& b, double now) {
    if (!b.flash_masked && !(b.flash_extra_seconds > 0.0)) return;
    auto& gs = g_onlineGuest;
    if (!gs.out.epoch || !gs.out.Open(online_specials::Move::Flash)) {
        RM_LOGW("flash pouch: the throw not sent (the host has not answered the last uses)");
        return;
    }
    if (gs.waitingSince < 0.0) gs.waitingSince = now;
    RM_LOGI("flash pouch: threw a flash grenade; the host stuns the masked by it");
}

// The host: both players' overcharged hits, each bolt by its shooter's build. Each PC: OVERCHARGED as its player's charge comes.
void DriveOnlineOvercharge(double now) {
    auto& t = g_onlineTraits;
    auto* session = OnlineHostSpecialsSession();
    bool charged = !g->onlineWave.isHost && t.hostSaysCharged && OnlineBagIsPlayers();
    if (session) session->WithSeatRun(0, [&](rm::RunController& run) { charged = run.Overcharged(); });
    if (charged && !t.charged) {
        g->notice = "OVERCHARGED";
        g->noticeUntil = now + 1.5;
    }
    t.charged = charged;
    if (g_overchargeBolts.empty()) return;
    const std::vector<OverchargeBolt> bolts = std::exchange(g_overchargeBolts, {});
    auto& combat = g_onlineStageCombat;
    if (!session || !combat.started || combat.cleared || !combat.tracker) return;
    for (const OverchargeBolt& b : bolts) {
        if (!b.attacker || !b.enemy || now - b.at > 1.0 || !combat.context.HasSeat(b.seat) ||
            combat.context.actors[b.seat].object != b.attacker) continue;
        rm::SkinBuild::Overcharge oc;
        session->WithSeatRun(b.seat, [&](rm::RunController& run) { oc = run.state().character.build.overcharge; });
        if (oc.every <= 0) continue;
        const int damage = static_cast<int>(std::lround(oc.damage));
        const std::uintptr_t from = b.seat == 0 ? 0 : b.attacker;  // the guest's gun is on its PC: from its copy here
        int struck = 0;
        for (const std::uintptr_t enemy : EnemiesOnBolt(b.attacker, b.enemy, oc)) {
            const auto hp = combat.tracker->Find(enemy) ? engine::ReadHp(enemy) : std::nullopt;
            if (!hp || hp->hp <= 0) continue;
            // A killing one blown away first, as every online special's hit (nothing here watches the ones left standing dead).
            if (damage >= hp->hp) engine::StartAction(enemy, re5::off::kEm10DmgFlyoff, ReactionClass(re5::off::kEm10DmgFlyoff));
            if (director::Damage(enemy, damage)) {
                ++struck;
                g_specialVictims[enemy] = now;
                g_onlineSpecialCredit[enemy] = {b.seat, now};
                combat.personal[static_cast<std::size_t>(b.seat)].Damage(std::min(damage, hp->hp), now);
                OnlineNoteHurt(enemy, b.seat, std::min(damage, hp->hp), hp->max, now);
            }
            AddArc(from, enemy, now, 0.45);
        }
        if (b.seat > 0) {
            t.earned[b.seat].Bolt(static_cast<std::uint16_t>(ReadOr<std::uint32_t>(b.enemy + 0xD80, 0) & 0xFFFFu));
            combat.nextSnapshot = 0.0;
        }
        RM_LOGI("overcharge: seat %d's bolt through %d enemies (%d each, %.0f m)", b.seat, struck, damage, oc.range_m);
    }
}

// ---- Grab breaks online ------------------------------------------------------------------------------------------------------
// The enemies are the host's: it throws the grabber off either player whose build (or form, or Twin Fury) breaks holds, by that
// player's run. The holds whose release starts an action of the player's (kGrabFamilies' releaseAction) end on that player's own
// PC, so the guest starts its own once the host has said the grab was broken; and a guest still held kGuestGrabWait after (the
// host never saw the hold, or the guest's Twin Fury, which only its PC knows) breaks it on its own copy, whose freed player is
// the one the host's copies.
constexpr double kGuestGrabWait = 0.5;
void DriveOnlineGrabs(double now) {
    auto& t = g_onlineTraits;
    if (g->onlineWave.isHost) {
        auto* session = OnlineHostSpecialsSession();
        auto& combat = g_onlineStageCombat;
        if (!session || !combat.started || combat.cleared) return;
        for (int seat = 0; seat < combat.context.players; ++seat) {
            const auto s = static_cast<std::size_t>(seat);
            bool breaks = seat == 0 && g->devBreakGrabs;
            session->WithSeatRun(seat, [&](rm::RunController& run) { breaks = breaks || run.BreaksGrabs(now); });
            if (!breaks || !BreakGrab(combat.context.actors[s].object, t.grabBroken[s], OnlineBossUnit(), seat == 0)) continue;
            if (seat == 0) {
                SayGrabBroken(now);
            } else {
                t.earned[seat].Grab();
                combat.nextSnapshot = 0.0;
            }
        }
        return;
    }
    const bool told = std::exchange(t.hostBrokeGrab, false);
    auto* shadow = OnlineGuestShadow(false);
    const auto player = engine::LocalPlayer();
    std::uintptr_t action = 0;
    const std::string name = shadow && shadow->HasActiveRun() && shadow->phase() == rm::Phase::ArenaActive &&
                                     (shadow->BreaksGrabs(now) || g->devBreakGrabs)
                                 ? PlayerHold(player, action)
                                 : std::string();
    const GrabFamily* f = nullptr;  // a boss's or a Uroboros' hold is the host's to end, by its own escape
    for (const GrabFamily& k : kGrabFamilies) {
        if (name.rfind(k.family, 0) == 0) f = &k;
    }
    if (!f) {
        t.heldIn = 0;
        return;
    }
    if (action != t.heldIn) {
        t.heldIn = action;
        t.heldSince = now;
        t.heldTried = false;
    }
    if (t.heldTried || !((told && f->releaseAction >= 0) || now - t.heldSince >= kGuestGrabWait)) return;
    t.heldTried = true;
    if (told) {
        const bool released = StartPlayerAction(player, f->releaseAction);
        RM_LOGI("grab immunity: %s broken by the host: this player %s", name.c_str(), released ? "let go" : "not released (its action refused)");
        if (released) return;
    }
    std::uintptr_t tried = 0;
    if (BreakGrab(player, tried, 0, true)) SayGrabBroken(now);
}

// ---- The tick ------------------------------------------------------------------------------------------------------------------
// The guest: what its perks earned since the last heartbeat.
void HearOnlineTraits(std::uint64_t run, double now) {
    auto& t = g_onlineTraits;
    const auto hud = OnlineCombatHud();
    if (!hud || !hud->traits) return;
    const auto news = t.heard.Hear(run, *hud->traits);
    t.speed = static_cast<double>(hud->traits->moveSpeed) / netprobe::ArenaTraits::kGameSpeed - 1.0;
    t.hostSaysCharged = hud->traits->charged;
    if (!news.Any()) return;
    rm::SkinBuild build;
    if (const auto* shadow = OnlineGuestShadow(false)) build = shadow->state().character.build;
    for (const auto& [item, count] : news.items) OweOnlineItem(item, count, "its perks, the host's count");
    if (news.refills > 0) RefillHeldGun(std::min(1.0, build.kill_refill_fraction * news.refills), now, build);
    ReloadHeldGunOnMelee(news.reloads > 0);
    if (news.grabs > 0) {
        t.hostBrokeGrab = true;
        SayGrabBroken(now);
    }
    if (news.bolt && build.overcharge.every > 0) {
        for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
            if (static_cast<std::uint16_t>(ReadOr<std::uint32_t>(e.object + 0xD80, 0) & 0xFFFFu) != *news.bolt) continue;
            for (const std::uintptr_t enemy : EnemiesOnBolt(engine::LocalPlayer(), e.object, build.overcharge)) AddArc(0, enemy, now, 0.45);
            break;
        }
    }
}

void DriveOnlineTraits(double now) {
    auto& t = g_onlineTraits;
    if (!g_onlineStageStartup && !OnlineMapTravelOn()) {
        // The run is over: the item table has the game's own sizes again, and every drop is the game's.
        if (t.stacks) RestoreBuildStacks();
        if (t.drops) world::SetDropRules({});
        t.stacks = t.drops = false;
        t.stacksGeneration = -1;
        return;
    }
    if (!g_onlineStageStartup || !OnlineArenaOwnsMatch()) return;
    const std::uint64_t run = g_onlineStageStartup->sittingEpoch;
    if (run == 0) return;
    OnlineTraitsOf(run);
    if (!g->onlineWave.isHost) HearOnlineTraits(run, now);
    else if (auto* session = OnlineHostSpecialsSession()) OnlineGiveArenaGifts(*session, run);
    SayOnlineGift();
    // The build's stack sizes in the item table, once an arena: the slots held are raised with them, in the fight and each tick of
    // it (SyncBuildStackSlots). A saved run back at a won arena's reward has no fight: before its reward is laid out by them.
    const bool wonBack = g_onlineStageStartup->wonStart && g->onlineWave.displayPhase == 2;
    if ((OnlineBagIsPlayers() || wonBack) && (t.stacksGeneration != g->matchGeneration || t.stacksArena != g->onlineWave.arenaNumber)) {
        if (const auto build = OnlineOwnBuild()) {
            if (t.stacks && t.stacksGeneration < 0) RestoreBuildStacks();  // the run before this one's
            t.stacksGeneration = g->matchGeneration;
            t.stacksArena = g->onlineWave.arenaNumber;
            t.stacks = true;
            ApplyBuildStacks(&*build);
        }
    }
    if (!OnlineBagIsPlayers()) return;
    DeliverOwedItems(now);
}

// ---- Drops -------------------------------------------------------------------------------------------------------------------------
// The drops of an online arena (2026-12-10). Online arenas never pass ArenaBegan, which sets offline's drop rules: neither PC
// logged a "world: drops" line in the 2026-12-09 sessions, so each pickup was the game's own choice, made for the guns its copy
// of the other player holds (their costume's own loadout: online_drops.h), and an offline run's rules from before would have
// stayed. Each online arena takes the own-ammo rule (PartnerAmmoSwap acts online) at once, and this PC's player's build's own
// (Scavenger's, Chemist's, Safari Chris's: 2026-12-21) once their run is known: a drop changes as this PC's player takes it.
// The host's game makes every drop of the match, and makes its ammo for a gun one of the two players holds (TeamAmmoDrop,
// 2026-12-23); what the partner takes leaves this PC's ground even when their copy here has no room for it (MrPatriot's herb).
void DriveOnlineDrops() {
    static int generation = -1, builtFor = -1;
    if (!OnlineArenaOwnsMatch() || builtFor == g->matchGeneration) return;
    world::DropRules drops;
    drops.ownAmmo = &PartnerAmmoSwap;
    drops.dropAmmo = &TeamAmmoDrop;
    drops.clearPartnerTakes = true;
    bool built = false;
    WithSpecialsRun([&] {
        if (!SpecialsOnline() || !SpecialsRun().HasActiveRun()) return;
        built = true;
        AddBuildDrops(drops, SpecialsRun().state().character.build);
    });
    if (!built && generation == g->matchGeneration) return;
    if (generation != g->matchGeneration) {
        RM_LOGI("online drops: arena %d: ammo none of this player's guns takes is picked up as ammo for theirs; %s", g->onlineWave.arenaNumber,
                g->onlineWave.isHost ? "the drops made here are ammo for a gun one of the two players holds"
                                     : "the drops are the host's (ammo for a gun one of the two players holds)");
    }
    generation = g->matchGeneration;
    if (built) builtFor = g->matchGeneration;
    world::SetDropRules(drops);
    g_onlineTraits.drops = true;
}
