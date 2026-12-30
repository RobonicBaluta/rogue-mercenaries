// Supply crates online (desk online-2: the Online: Next Moves workshop's o-parity, "Solo's boss-arena extras online", and its
// S1 "both": "Both see both crates. Your crate is gold on your screen and blue on your partner's (HOST 1'S SUPPLY). Only its
// owner takes it; your partner breaking it puts it back, as in split screen."). online_supply.h has the message and the rules.
//
// Called on the game thread with the run mutex, beside the chests and the hourglasses (online_stage_engine_runtime.inc). Each
// PC runs its own player's crate as solo's DriveSupplyCrates does (dry, wait_seconds, a free chest spot of the map a walk away,
// break it, stand still), its rounds go into its own grid through the chests' guarded grant (OnlineArenaChests::Grant), and it
// shows the partner's crate as a statue of its own that stands again when broken. What only the host's run knows (a fight
// arena, each seat's Supply Line and take length, the Quartermaster's Bet) rides in the host's message. Every step logs a
// line beginning "online supply:". A fight arena's crate follows solo's boss rules (the Better Resupply on Bosses workshop,
// 2026-12-25: SupplyRules, running low, away from the boss, a handgun stack's worth); its rounds times this PC's player's
// supply_rounds_mult (OnlineOwnBuild: the host's seat, the guest's shadow run; Scavenger 1.5).
struct OnlineSupply {
    using State = online_supply::State;
    std::uint64_t epoch = 0;
    int generation = -1;
    bool host = false;
    std::string partnerLabel;  // "<NAME>'S SUPPLY " (the partner's crate's marker)
    // What the host's run says: the host reads its session, the guest hears it in the host's message.
    bool heard = false;            // known for this arena (the guest: a host message came)
    bool fight = false;            // a boss or a champion fight (once seen, the arena's)
    bool line = false;             // this PC's player has Supply Line
    bool noAmmo = false;           // the Quartermaster's Bet keeps ammo out
    double takeMult = 1.0;         // this PC's player's take length (Scavenger 0.5)
    struct Stream {
        bool line = false;
        std::uint8_t take = 100;
        std::uint32_t curses = 0;
        double owes = 0.0;
        std::uint32_t sequence = 0;
        online_supply::Message sent{};
        double nextSend = 0.0, retryAt = 0.0;
    };
    std::array<Stream, online_roster::kMaxPeers> links{};
    double nextFacts = 0.0;
    // Each seat's curses (cursecard::Pack; 0 the host's, 1 the guest's) for the curse card and the RUN card: the host's from its
    // run (Facts), the guest's from the host's message (Hear). Known with `heard`.
    std::array<std::uint32_t, 2> curses{};
    // Frailty (curse_toll.h): the host's count of what the guest's guns cost it this arena (a share of its full health); the
    // guest's of what it heard of it.
    cursetoll::Heard toll;
    // The Quartermaster's Bet (2026-12-22, card E; online_round_bet.h): this PC's player's rounds kept as DriveRoundBet last
    // counted them (the guest sends them with its crate), and the host's of the guest's as its newest message said (-1: none).
    int ownRounds = -1;
    online_bet::GuestCounts guestRounds;
    int toldHere = -1;  // the "crates on/off" line logged (0/1)
    // This PC's own crate.
    online_supply::Crate mine;
    std::uintptr_t unit = 0;  // its statue standing
    double placeAt = 0.0;     // when it stands (again); 0 while it stands or is being taken
    int failures = 0;
    supply::Take take;
    double drySince = -1.0;
    bool fullLogged = false, noSpotLogged = false;
    // Its rounds once taken: the chests' guarded grant, tried for five seconds; the crate taken (it stands again when none
    // were given).
    std::optional<supply::Gift> gift;
    online_supply::Crate giftCrate;
    std::size_t giftKinds = 0;
    double giftSince = -1.0;
    std::uint32_t taken = 0;  // crates taken this arena (each grant's revision)
    online_inventory::Journal grants;
    // The partner's crate as its newest message has it, and this PC's statue of it.
    online_supply::Crate partner;
    struct Statue {
        std::uintptr_t unit = 0;
        std::array<float, 3> at{};
        int spot = -1;
        double placeAt = 0.0;
        int failures = 0;
    };
    int players = 2, local = 0;
    online_supply::GroupSpots spotsBySeat{};
    std::array<Statue, 4> statues{};
    // The messages.

    static const rm::EconomyConfig::SupplyCrates& Config() { return g->content->economy().supply_crates; }
    const char* Side() const { return host ? "host" : "guest"; }
    static void Retire(std::uintptr_t& u, const std::array<float, 3>& at) {
        if (!u) return;
        const float p[3] = {at[0], at[1], at[2]};
        world::RetireChest(u, p);
        u = 0;
    }

    void Clear(bool retire) {
        if (retire && generation == g->matchGeneration && g->match.inMatch) {
            Retire(unit, mine.at);
            for (auto& statue : statues) Retire(statue.unit, statue.at);
        }
        if (epoch && (mine.state != State::None || gift)) {
            RM_LOGI("online supply: %s: the arena is over: your crate is gone%s", Side(), gift ? " (its rounds not given)" : "");
        }
        *this = {};
    }

    // The host's run: a fight, each seat's Supply Line and take length, the Bet (twice a second).
    void Facts(online_run::HostSession& session, double now) {
        if (now < nextFacts) return;
        nextFacts = now + 0.5;
        fight = fight || session.Champion() != nullptr || session.Boss() != nullptr;
        bool bet = false;
        for (int seat = 0; seat < session.Seats(); ++seat) {
            session.WithSeatRun(seat, [&](rm::RunController& run) {
                const bool has = run.HasPerkEffect(rm::EffectKind::SupplyCratesEverywhere);
                const double mult = run.state().character.build.supply_take_mult;
                if (seat == 0) {
                    line = has;
                    takeMult = mult;
                } else {
                    links[seat - 1].line = has;
                    links[seat - 1].take = online_supply::TakePercent(mult);
                }
                const rm::StopArenaMods* mods = run.HasActiveRun() ? run.ArenaStopMods() : nullptr;
                bet = bet || (mods != nullptr && mods->no_ammo_drops);
                // The stops' list (the shipped one, the same file on both PCs) numbers the curses on the wire.
                const auto packed = cursecard::Pack(cursecard::ToWire(run.HeldCurses(), g->content->stops().curses));
                if (seat < 2) curses[seat] = packed;
                if (seat) links[seat - 1].curses = packed;
            });
        }
        noAmmo = bet;
        heard = true;
    }

    // The partner's newest message: its crate; the guest's facts from the host's.
    void Hear(const rm::MapDef& map) {
        const auto m = netprobe::LatestSupply(epoch);
        if (!m || m->fromHost == host) return;
        if (netprobe::CurrentPeer() == 0) partner = m->crate;
        if (!host && players > 2) spotsBySeat = online_supply::ForGuest(m->others, local);
        const int sender = host ? netprobe::CurrentPeer() + 1 : 0;
        const auto spot = m->crate.spot;
        const bool onMap = spot < map.chests.size() && online_supply::SameSpot(m->crate.at, map.chests[spot]);
        spotsBySeat[sender] = online_supply::SiteCode(m->crate, onMap);
        if (host) {
            guestRounds.Note(netprobe::CurrentPeer(), epoch, m->rounds);
            if (m->flareCrate) OnlineFlareGuestBroke(epoch);  // the Signal Flare's crate, broken open on the guest's PC
            return;
        }
        heard = true;
        fight = fight || m->fightArena;
        line = m->guestSupplyLine;
        noAmmo = m->noAmmoDrops;
        takeMult = online_supply::TakeMult(m->guestTakePercent);
        curses = m->curses;
        if (const double fresh = toll.Fresh(m->guestToll); fresh > 0.0) g_curseBlood[1].Add(fresh);
    }

    // The chest spots a new crate may not take: a chest of the arena standing there, the partner's crate, an hourglass.
    std::vector<bool> TakenSpots(const rm::MapDef& map) const {
        const auto& spots = map.chests;
        std::vector<bool> out(spots.size(), false);
        const auto& glasses = g_onlineBonus.shown;
        for (std::size_t i = 0; i < spots.size(); ++i) {
            if (i >= online_supply::kMaxSpots) {
                out[i] = true;  // the message's spots
                continue;
            }
            const auto bit = UINT64_C(1) << i;
            out[i] = ((g_onlineChests.state.sites & bit) && !(g_onlineChests.state.opened & bit)) ||
                     (partner.state != State::None && partner.spot == i) || OnlineFlareKeepsFree(spots[i]);
            for (int s = 0; s < players; ++s) if (online_supply::SiteIndex(spotsBySeat[s]) == static_cast<int>(i)) out[i] = true;
            for (std::size_t s = 0; s < std::min<std::size_t>(glasses.siteCount, glasses.sites.size()); ++s) {
                const auto& at = glasses.sites[s].at;
                out[i] = out[i] || std::hypot(at[0] - spots[i][0], at[2] - spots[i][2]) < 100.0;
            }
        }
        return out;
    }

    void DriveMine(const rm::MapDef& map, bool active, double now) {
        const auto& cfg = Config();
        if (!active) {
            if (mine.state != State::None) {
                Retire(unit, mine.at);
                RM_LOGI("online supply: %s: the arena's fight is over: your crate is gone", Side());
                mine = {};
            }
            drySince = -1.0;
            return;
        }
        const std::uintptr_t player = engine::LocalPlayer();
        const auto hp = player ? engine::ReadHp(player) : std::nullopt;
        // The partner drew the same spot meanwhile: the guest's moves (a new spot at once), the host's stays.
        if (mine.state == State::Standing && (online_supply::MustMove(mine, partner, host) ||
            online_supply::EarlierClaim(spotsBySeat, local, mine.spot))) {
            Retire(unit, mine.at);
            RM_LOGI("online supply: guest: your crate and your partner's drew chest spot %u; yours moves", mine.spot);
            mine = {};
            drySince = now - cfg.wait_seconds;
        }
        // Dry long enough with no crate (a fight arena: running low): one drops at a free chest spot a walk away (a fight
        // arena: away from the boss).
        if (mine.state == State::None && !gift) {
            const bool here = heard && online_supply::CratesOnline(cfg.enabled, fight, line, noAmmo);
            const SupplyRules rules = SupplyRulesFor(fight);
            bool room = false;
            double left = -1.0;
            if (!here || !player || !hp || hp->hp <= 0 || !SupplyWanted(rules, &room, &left)) {
                drySince = -1.0;
            } else if (!room) {
                drySince = -1.0;
                if (!std::exchange(fullLogged, true)) {
                    RM_LOGI("online supply: %s: %s with a full grid: no crate until a cell is free", Side(), left >= 0.0 ? "low" : "dry");
                }
            } else if (drySince < 0.0) {
                drySince = now;
            } else if (now - drySince >= cfg.wait_seconds) {
                drySince = -1.0;
                float at[3] = {};
                UnitPosition(player, at);
                const supply::Point from = {at[0], at[1], at[2]};
                double bossMeters = -1.0;
                const auto pick = PickSupplySpot(rules, map.chests, TakenSpots(map), from, &bossMeters);
                if (!pick) {
                    if (!std::exchange(noSpotLogged, true)) {
                        RM_LOGW("online supply: %s: dry, but no chest spot of the map is free (%zu spots)", Side(), map.chests.size());
                    }
                } else {
                    const auto& spot = map.chests[*pick];
                    mine = {State::Standing, static_cast<std::uint8_t>(*pick), 0,
                            {static_cast<float>(spot[0]), static_cast<float>(spot[1]), static_cast<float>(spot[2])}};
                    placeAt = now;
                    failures = 0;
                    if (left >= 0.0) {
                        RM_LOGI("online supply: %s: low (%.2f of a boss crate left); your crate at chest spot %zu of %zu, %.0f m away, %s",
                                Side(), left, *pick, map.chests.size(), supply::Distance(from, spot) / 100.0,
                                bossMeters >= 0.0 ? (std::to_string(std::lround(bossMeters)) + " m from the boss").c_str() : "no boss standing");
                    } else {
                        RM_LOGI("online supply: %s: dry; your crate at chest spot %zu of %zu, %.0f m away", Side(), *pick, map.chests.size(),
                                supply::Distance(from, spot) / 100.0);
                    }
                }
            }
        }
        // It stands (new, or again after a break or a cancelled take); one that never stands is given up.
        if (mine.state == State::Standing && !unit && placeAt > 0.0 && now >= placeAt) {
            const float pos[3] = {mine.at[0], mine.at[1], mine.at[2]};
            unit = world::PlaceChest(pos, 30);
            if (unit) {
                placeAt = 0.0;
                failures = 0;
                RM_LOGI("online supply: %s: your crate stands at %.0f %.0f %.0f -> %08X", Side(), pos[0], pos[1], pos[2],
                        static_cast<unsigned>(unit));
            } else if (++failures >= kSupplyTries) {
                RM_LOGW("online supply: %s: your crate never stood at %.0f %.0f %.0f (%d tries); given up", Side(), pos[0], pos[1], pos[2],
                        failures);
                mine = {};
            } else {
                placeAt = now + 2.5;
                if (failures == 1) RM_LOGW("online supply: %s: your crate was not placed at %.0f %.0f %.0f; trying again", Side(), pos[0], pos[1], pos[2]);
            }
        }
        // The take: standing still to the end gives the rounds; a step away, a hit or going down puts the crate back.
        if (mine.state == State::Taking) {
            float p[3] = {};
            if (player) UnitPosition(player, p);
            const int health = hp ? hp->hp : 0;
            const supply::Step step = supply::StepTake(take, now, {p[0], p[1], p[2]}, health, cfg.still_radius);
            if (step == supply::Step::Running) {
                take.hp = health;  // a heal meanwhile is the new mark
                mine.progress = static_cast<std::uint8_t>(std::clamp(std::lround(supply::TakeShare(take, now) * 100.0), 0L, 100L));
            } else if (step == supply::Step::Done) {
                ++taken;
                const auto own = OnlineOwnBuild();
                gift = DrawSupplyGift(giftKinds, SupplyRulesFor(fight), own ? own->supply_rounds_mult : 1.0);
                giftSince = now;
                giftCrate = {State::Standing, mine.spot, 0, mine.at};
                mine = {};
                if (!gift) RM_LOGW("online supply: %s: took a crate, but carries no gun the crates have rounds for (%zu kinds)", Side(), giftKinds);
            } else {
                RM_LOGI("online supply: %s: your take cancelled (%s) after %.1f s; the crate stands again", Side(), supply::StepName(step),
                        now - take.started);
                mine.state = State::Standing;
                mine.progress = 0;
                placeAt = now + 2.5;
            }
        }
    }

    // The taken crate's rounds into this PC's grid, guarded as a chest's; given up after five seconds (busy, the grid changing).
    // None given (no cell for them now, or not given in time): the crate stands again where it was, to be taken again.
    void DriveGift(double now) {
        if (!gift) return;
        const auto got = g_onlineChests.Grant(0x100u + taken, static_cast<std::uint16_t>(gift->ammo), static_cast<std::uint32_t>(gift->count),
                                              grants, "supply crate");
        if (!got && now - giftSince < 5.0) return;
        const int given = got ? std::max(0, *got) : 0;
        RM_LOGI("online supply: %s: took a crate: %d of %d %04X (%s, one of %zu kinds carried)%s", Side(), given, gift->count,
                static_cast<unsigned>(gift->ammo), gift->category.c_str(), giftKinds,
                !got ? ": not given in 5 s" : *got < 0 ? ": the grid could not be checked after" : *got == 0 ? ": no room" : "");
        if (!got || *got == 0) {
            if (got) OnlinePickupNotice("No room for the supply crate's rounds: free a cell", now);
            if (mine.state == State::None && giftCrate.state == State::Standing) {
                mine = giftCrate;
                placeAt = now + 0.5;
                failures = 0;
                RM_LOGI("online supply: %s: nothing given: your crate stands again at chest spot %u", Side(), mine.spot);
            }
            gift.reset();
            return;
        }
        if (given > 0) {
            // The chest card (the QoL Ideas workshop), as solo's.
            lootcard::Card card;
            card.kind = lootcard::Kind::Crate;
            card.title = "SUPPLY CRATE";
            if (given < gift->count) card.note = std::to_string(gift->count - given) + " LOST: NO ROOM";
            lootcard::Part rounds;
            rounds.item = gift->ammo;
            rounds.name = Upper(GridItemName(gift->ammo));
            rounds.count = "x" + std::to_string(given);
            card.parts.push_back(std::move(rounds));
            PushLoot(0, std::move(card), now);
        }
        gift.reset();
    }

    // The partner's crate here: a statue of this PC's own at its spot while it stands there (not while they take it, and never
    // on this PC's own crate's spot: the guest's moves).
    void DrivePartner(const rm::MapDef& map, bool active, double now, int seat) {
        auto& [partnerUnit, partnerAt, partnerSpot, partnerPlaceAt, partnerFailures] = statues[seat];
        const int site = online_supply::SiteIndex(spotsBySeat[seat]);
        const bool mineThere = mine.state != State::None && mine.spot == site;
        const bool show = active && seat != local && online_supply::StandingSite(spotsBySeat[seat]) &&
                          static_cast<std::size_t>(site) < map.chests.size() &&
                          !mineThere && !online_supply::EarlierClaim(spotsBySeat, seat, site);
        if (partnerUnit && (!show || partnerSpot != site)) Retire(partnerUnit, partnerAt);
        if (!show) {
            partnerFailures = 0;  // taken, gone or moved: its next standing gets its tries again
            return;
        }
        if (partnerSpot != site) {
            partnerSpot = site;
            partnerFailures = 0;
            partnerPlaceAt = now;
            const auto& spot = map.chests[site];
            partnerAt = {static_cast<float>(spot[0]), static_cast<float>(spot[1]), static_cast<float>(spot[2])};
            RM_LOGI("online supply: %s: P%d crate at chest spot %d", Side(), seat + 1, site);
        }
        if (partnerUnit || now < partnerPlaceAt || partnerFailures >= kSupplyTries) return;
        const float pos[3] = {partnerAt[0], partnerAt[1], partnerAt[2]};
        partnerUnit = world::PlaceChest(pos, 30);
        if (partnerUnit) {
            partnerFailures = 0;
            return;
        }
        partnerPlaceAt = now + 2.5;
        if (++partnerFailures == 1 || partnerFailures == kSupplyTries) {
            RM_LOGW("online supply: %s: your partner's crate was not placed at %.0f %.0f %.0f (try %d of %d)", Side(), pos[0], pos[1], pos[2],
                    partnerFailures, kSupplyTries);
        }
    }

    // This PC's crate to the partner: at once when it changes, else three times a second.
    void Send(double now) {
        auto& link = links[netprobe::CurrentPeer()];
        auto& sent = link.sent;
        online_supply::Message m;
        m.epoch = epoch;
        m.fromHost = host;
        m.crate = mine;
        if (host) {
            if (players > 2) m.others = online_supply::Relay(spotsBySeat, netprobe::CurrentPeer() + 1);
            m.fightArena = fight;
            m.guestSupplyLine = link.line;
            m.noAmmoDrops = noAmmo;
            m.guestTakePercent = link.take ? link.take : 100;
            m.curses = {curses[0], link.curses};
            m.guestToll = cursetoll::ToWire(link.owes);  // with the next message: three times a second, not one a shot
        } else {
            m.rounds = std::clamp(ownRounds, -1, online_supply::kMaxBagRounds);  // with the next message too: a shot changes it
            m.flareCrate = OnlineFlareBrokenHere(epoch);
        }
        const bool changed = !sent.sequence || m.crate.state != sent.crate.state || m.crate.spot != sent.crate.spot ||
                             m.flareCrate != sent.flareCrate || m.others != sent.others ||
                             m.fightArena != sent.fightArena || m.guestSupplyLine != sent.guestSupplyLine ||
                             m.noAmmoDrops != sent.noAmmoDrops || m.guestTakePercent != sent.guestTakePercent || m.curses != sent.curses;
        if (now < link.retryAt || (!changed && now < link.nextSend)) return;
        m.sequence = ++link.sequence;
        if (netprobe::SendSupply(m)) {
            sent = m;
            link.nextSend = now + 0.33;
        } else {
            link.retryAt = now + 0.25;  // no binding yet: a moment later
        }
    }

    void Tick(OnlineExperimentalStartup& startup, bool active, double now) {
        auto* session = startup.host && startup.bridge ? startup.bridge->Session() : nullptr;
        const auto* map = g->content->FindMapByStage(startup.stage);
        if (!map || (startup.host && !session)) return;
        if (epoch != startup.epoch) {
            Clear(true);
            epoch = startup.epoch;
            generation = g->matchGeneration;
            host = startup.host;
            players = std::clamp(startup.groupPlayers, 2, 4);
            local = host ? 0 : std::clamp(startup.ownRunSeat, 1, players - 1);
            partnerLabel = Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER")) + "'S SUPPLY ";
        }
        if (session) Facts(*session, now);
        const int peers = session ? session->Seats() - 1 : 1;
        for (int p = 0; p < peers; ++p) {
            netprobe::PeerScope select(p);
            Hear(*map);
        }
        if (heard) {
            const auto& cfg = Config();
            const int here = online_supply::CratesOnline(cfg.enabled, fight, line, noAmmo) ? 1 : 0;
            if (here != toldHere && (here || fight || line || toldHere == 1)) {
                RM_LOGI("online supply: %s: arena epoch=%llu: crates %s for this PC's player (%s%s%s)", Side(),
                        static_cast<unsigned long long>(epoch), here ? "on" : "off", fight ? "a fight arena" : "not a fight arena",
                        line ? ", Supply Line" : "", noAmmo ? ", the Quartermaster's Bet keeps ammo out" : "");
            }
            toldHere = here;
        }
        DriveMine(*map, active, now);
        DriveGift(now);
        for (int s = 0; s < players; ++s) if (s != local) DrivePartner(*map, active, now, s);
        for (int p = 0; p < peers; ++p) {
            netprobe::PeerScope select(p);
            Send(now);
        }
    }

    // A time statue broke here that is no chest's (OnlineArenaChests::Collect, which has its handle, as the chests are found):
    // this PC's crate starts its take, its player within reach (broken farther: a shot, it stands again); the partner's statue
    // stands again (only its owner takes it). False: neither.
    bool Broken(std::uintptr_t u, double now, bool partnerBreak) {
        const auto& cfg = Config();
        if (!u) return false;
        if (mine.state == State::Standing && u == unit) {
            unit = 0;
            const std::uintptr_t player = engine::LocalPlayer();
            const auto hp = player ? engine::ReadHp(player) : std::nullopt;
            float p[3] = {};
            if (player) UnitPosition(player, p);
            const double reach = supply::Distance({p[0], p[1], p[2]}, {mine.at[0], mine.at[1], mine.at[2]});
            if (partnerBreak || !player || !hp || hp->hp <= 0 || reach > cfg.reach) {
                placeAt = now + 2.5;
                RM_LOGI("online supply: %s: your crate broke with you %.0f m away (a shot); it stands again", Side(), reach / 100.0);
                return true;
            }
            mine.state = State::Taking;
            mine.progress = 0;
            placeAt = 0.0;
            take = {now, supply::TakeSeconds(cfg.take_seconds, takeMult), {p[0], p[1], p[2]}, hp->hp};
            RM_LOGI("online supply: %s: you break your crate: stand still %.2f s", Side(), take.seconds);
            return true;
        }
        for (auto& statue : statues) if (u == statue.unit) {
            statue.unit = 0;
            statue.placeAt = now + 2.5;
            RM_LOGI("online supply: %s: your partner's crate broke here (only its owner takes it); it stands again", Side());
            return true;
        }
        return false;
    }
};
OnlineSupply g_onlineSupply;
// The Quartermaster's Bet keeps ammo out of this arena (the host's run says, the guest hears it in the crates' message).
bool OnlineAmmoKeptOut() { return g_onlineSupply.noAmmo; }
// The Quartermaster's Bet online (2026-12-22, card E): this PC's player's rounds kept, for the guest's crates' message; the
// host's of the guest's, from its newest one (-1: none heard this arena).
void OnlineOwnRounds(int rounds) { g_onlineSupply.ownRounds = rounds; }
int OnlineGuestRounds(std::uint64_t epoch, int players) {
    return g_onlineSupply.host ? g_onlineSupply.guestRounds.Total(epoch, players) : -1;
}

void DriveOnlineSupply(OnlineExperimentalStartup& startup, bool active, double now) { g_onlineSupply.Tick(startup, active, now); }
bool OnlineSupplyBroken(std::uintptr_t unit, double now, bool partner) { return g_onlineSupply.Broken(unit, now, partner); }
void ClearOnlineSupply(bool retire) { g_onlineSupply.Clear(retire); }
bool OnlineSupplyActive() { return g_onlineSupply.epoch != 0; }
bool OnlineSupplyGiving() { return g_onlineSupply.gift.has_value(); }
void OnlineCrateTollTaken(int points) {
    if (g_onlineSupply.mine.state == online_supply::State::Taking) g_onlineSupply.take.hp -= points;
}
void OnlineGuestOwes(int seat, double share) {
    if (g_onlineSupply.host && seat >= 1 && seat <= online_roster::kMaxPeers && std::isfinite(share) && share > 0.0)
        g_onlineSupply.links[seat - 1].owes += share;
}
bool OnlineSeatCurses(std::array<std::uint32_t, 2>& out) {
    if (!g_onlineSupply.epoch || !g_onlineSupply.heard) return false;
    out = g_onlineSupply.curses;
    return true;
}
