// Called on the game thread with the run mutex. Only the host rolls the run's real chest.
// The network identifies a surveyed map site. Each machine owns its statue and local inventory.
// Solo's chests online (2026-12-28, the "Online: the next batch" workshop, desk next-things-for-online): a chest's gun (solo's 12%,
// the Fidelity Card's every third chest of its carrier) goes to its opener's grid as the chest's item does, into their own storage
// when it has no room (sold when that is full); a chest's refine goes to the gun in the opener's hands (the guest's Open says which).
// Every chest logs "online chest: host: player N opened site S holding XXXX: ..." on the host and its card on the opener's PC.
// A chest is its opener's (2026-12-29, Discord 1587527121151201320): the host's PC breaks the guest's statues too, so each PC
// claims only its own player's break (online_chest::BrokeBy) and logs "site S broke for the partner" for the other's.
struct OnlineArenaChests {
    using State = online_chest::State;
    using Request = online_chest::Request;
    using Kind = online_chest::Kind;
    using Outcome = online_chest::Outcome;
    using Loot = online_run::HostSession::ChestLoot;
    State state{};  // the map on this PC and, on guests, their own delivery
    std::array<State, online_roster::kMaxPeers> answers{};
    std::optional<Request> pending;
    std::optional<Loot> localLoot;
    std::optional<Loot> guestLoot;
    unsigned localSite = 0;
    int generation = -1;
    bool host = false;
    std::uintptr_t owner = 0;
    int stage = 0;
    std::array<std::uintptr_t, 64> statues{};
    std::array<double, 64> retryAt{};
    std::array<std::uint16_t, 64> heldAt{};  // the gun in this player's hands when each chest broke: its refine's
    std::array<bool, 64> heldForGuest{};     // the host's PC: a site broken for the guest, its statue kept down until the guest's Open
    std::deque<unsigned> requests;
    online_inventory::Journal grants;
    double nextSend = 0, grantSince = -1, closingProgress = -1;

    void Clear(bool retire) {
        if (retire && generation == g->matchGeneration && g->match.inMatch) {
            if (const auto* map = g->content->FindMapByStage(stage)) {
                const auto count = std::min(map->chests.size(), statues.size());
                for (std::size_t i = 0; i < count; ++i) Retire(i, map->chests[i]);
            }
        }
        *this = {};
    }

    void Retire(std::size_t i, const std::array<double, 3>& at) {
        if (!statues[i]) return;
        const float p[3] = {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])};
        world::RetireChest(statues[i], p);
        statues[i] = 0;
    }

    void Place(const rm::MapDef& map, bool active, double now) {
        for (std::size_t i = 0; i < std::min(map.chests.size(), statues.size()); ++i) {
            const auto bit = UINT64_C(1) << i;
            const auto& at = map.chests[i];
            if (!active || !(state.sites & bit) || (state.opened & bit)) { Retire(i, at); continue; }
            if (statues[i] || now < retryAt[i] || (pending && pending->site == i) ||
                std::find(requests.begin(), requests.end(), i) != requests.end()) continue;
            const float pos[3] = {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2])};
            statues[i] = world::PlaceChest(pos, 30);
            retryAt[i] = now + 2.5;
        }
    }

    void Collect(const rm::MapDef& map, bool active, double now) {
        const int pickups = TakeTimeBonusPickups();
        for (int n = 0; n < pickups; ++n) {
            std::uintptr_t unit = 0, opener = 0;
            float pos[3]{};
            if (!TakeTimeBonusPosition(pos, &unit, &opener) || !active || !unit) continue;
            const auto found = std::find(statues.begin(), statues.end(), unit);
            if (found == statues.end()) {
                // The Signal Flare's crate (online_flare_drive.inc), a supply crate's (online_supply_drive.inc), or nothing of ours.
                if (NemesisCaseBroken(unit, pos, now)) continue;  // Nemesis' supply case (nemesis_fight.inc)
                if (!OnlineFlareCrateBroken(unit, now)) (void)OnlineSupplyBroken(unit, now,
                    online_chest::BrokeBy(opener, owner, engine::LocalPlayer()) == online_chest::Breaker::Partner);
                continue;
            }
            const auto site = static_cast<unsigned>(found - statues.begin());
            if (site >= map.chests.size()) continue;
            const auto& expected = map.chests[site];
            if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) ||
                std::abs(pos[0] - expected[0]) > 4 || std::abs(pos[1] - expected[1]) > 4 ||
                std::abs(pos[2] - expected[2]) > 4) continue;
            *found = 0; // this statue is already running its native break animation
            retryAt[site] = now + 2.5;
            if (state.opened & (UINT64_C(1) << site)) continue;
            if (online_chest::BrokeBy(opener, owner, engine::LocalPlayer()) == online_chest::Breaker::Partner) {
                // The partner's break (the host's PC breaks the guest's statues too: Discord 1587527121151201320): the partner's
                // PC asks for it with its own Open, and the host's run opens it for them. The host's PC keeps its statue down
                // until that Open is answered (Host: it can wait behind the guest's earlier chests' deliveries), a minute at
                // most; the guest's PC stands the host's again as the host's own does (the host answers its own breaks at once).
                if (host) { heldForGuest[site] = true; retryAt[site] = now + 60.0; }
                RM_LOGI("online chest: %s: site %u broke for the partner (%08X): theirs, their PC asks for it", host ? "host" : "guest",
                        site, static_cast<unsigned>(opener));
                continue;
            }
            heldAt[site] = HeldGun();
            requests.push_back(site);
        }
    }

    static bool OwnerGuard(void* context, std::uint64_t epoch, std::uint32_t, int gen, std::uintptr_t player) {
        auto& c = *static_cast<OnlineArenaChests*>(context);
        if (!player || player != c.owner || player != engine::LocalPlayer() || c.generation != gen ||
            c.state.epoch != epoch || !OnlineArenaOwnsMatch() || g->matchGeneration != gen ||
            !IsOnlineMercenaries() || rmre5::host::OnlineStageKey() != c.stage ||
            ReadOr<int>(player + re5::off::kPlayerControl, -1) != 0 || !OnlineRemoteCachesDisjoint(player)) return false;
        const auto ex = netprobe::GetArenaExchangeStatus();
        return ex.armed && ex.hasSnapshot && ex.localIsHost == c.host && ex.peerReady && ex.localReady &&
               !ex.snapshotStale && ex.snapshot.epoch == epoch &&
               (ex.snapshot.phase == netprobe::ArenaPhase::Active || ex.snapshot.phase == netprobe::ArenaPhase::Cleared);
    }

    // The gun in this PC's player's hands (its game item; 0: none, or a grenade): a chest's refine goes to it.
    static std::uint16_t HeldGun() {
        const std::uintptr_t slot = EquippedGunSlot();
        const auto item = slot ? ReadOr<std::uint32_t>(slot + re5::off::kSlotItemId, 0) : 0u;
        return item <= 0xFFFF && online_chest::Gun(static_cast<std::uint16_t>(item)) ? static_cast<std::uint16_t>(item) : std::uint16_t{0};
    }

    // A positive return is verified in the owner's native grid. A busy action or an
    // unreadable inventory changes nothing. After five seconds it goes to the player's own storage (sold when that is full).
    std::optional<int> Deliver(unsigned site, std::uint16_t item, std::uint32_t count, double now) {
        if (!count) return 0;
        if (grantSince < 0) grantSince = now;
        if (now - grantSince >= 5.0) return 0;
        return Grant(site + 1, item, count, grants, "chest");
    }

    // `count` of `item` into this PC's player's grid, guarded as a chest's (the supply crates' too: online_supply_drive.inc,
    // with their own `journal` and revisions): the units given, verified; none: not now (busy, unreadable, changed
    // meanwhile); -1: a partial apply that could not be verified.
    std::optional<int> Grant(std::uint32_t revision, std::uint16_t item, std::uint32_t count, online_inventory::Journal& journal,
                             const char* why) {
        if (!count) return 0;
        if (!OwnerGuard(this, state.epoch, revision, generation, owner)) return std::nullopt;
        const auto action = engine::CurrentActionName(owner);
        if (!(ReadOr<std::uint32_t>(owner + re5::off::kPlayerActionFlags, 0) & re5::off::kActionDone) &&
            (action.find("reload") != std::string::npos || action.find("item_use") != std::string::npos ||
             action.find("weapon_change") != std::string::npos)) return std::nullopt;
        OnlineInventoryLocalView before;
        if (!ReadOnlineInventoryLocal(owner, before)) return std::nullopt;
        OnlineStartingGridRules rules{&before, 0, 0};
        const auto plan = online_stage::PlanRewardGrid(before.cells, {{item, static_cast<int>(count), why}},
            OnlineStartingItemCapacity, &rules, CanCreateOnlineRewardItem, OnlineNewRecordCapacity);
        if (!plan || plan->target == before.cells) return 0;
        // A gun is one record whatever its magazine holds: counted by its records.
        const bool gun = online_chest::Gun(item);
        auto total = [&](const OnlineInventoryLocalView& view) -> std::optional<int> {
            int units = 0;
            for (std::size_t i = 0; i < view.allRecords.size(); ++i) {
                if (!view.allRecords[i] || view.allIds[i] != item) continue;
                int n = 0;
                if (!SafeRead(view.allRecords[i] + re5::off::kSlotCount, n) || n < 0 ||
                    n > online_inventory::kMaxCount) return std::nullopt;
                units += gun ? 1 : n;
            }
            return units;
        };
        const auto previous = total(before);
        if (!previous) return std::nullopt;
        const auto applied = ApplyOnlineInventoryCommand(plan->target, state.epoch, revision, generation, true,
                                                         OwnerGuard, this, &before.cells, &journal);
        if (applied.status == OnlineInventoryApplyStatus::ChangedBeforeApply) return std::nullopt;
        if (applied.status == OnlineInventoryApplyStatus::Applied || applied.status == OnlineInventoryApplyStatus::AlreadyApplied)
            return static_cast<int>(count) - plan->overflowCounts[0];
        if (applied.status == OnlineInventoryApplyStatus::PartialOrInterrupted) {
            OnlineInventoryLocalView after;
            if (!OwnerGuard(this, state.epoch, revision, generation, owner) || !ReadOnlineInventoryLocal(owner, after))
                return -1;
            const auto observed = total(after);
            if (!observed || *observed < *previous || *observed - *previous > static_cast<int>(count)) return -1;
            return *observed - *previous;
        }
        return 0; // native preflight refused before any change
    }

    static online_chest::Contents ContentsOf(const Loot& loot) {
        return {loot.item, loot.count, loot.gunTier, loot.refinedItem, loot.refinedTier, loot.charm};
    }
    static Loot LootOf(const State& s) {
        return {s.outcome, s.item, s.count, s.supplies, s.gunTier, s.refinedItem, s.refinedTier, s.charm};
    }

    void Notice(unsigned site, const Loot& loot, std::uint32_t received, std::int64_t chestSupplies, std::int64_t sale = 0,
                bool stored = false) const {
        const auto outcome = loot.outcome;
        // OpenChestSite reports this player's share. The overflow sale also belongs to this opener.
        const std::int64_t totalSupplies = chestSupplies + std::max<std::int64_t>(0, sale);
        // The chest card (the QoL Ideas workshop, 2026-12-14): this PC's opener's, as offline; the partner's chests later. Its
        // gun, refine and charm as solo's card shows them (online_chest_card.h, 2026-12-28).
        std::string line;
        if (outcome == Outcome::Locked) PushLoot(0, LockedCard(), Now());
        else if (outcome == Outcome::AlreadyOpened) OnlinePickupNotice("Your partner opened that chest.", Now());
        else if (outcome == Outcome::Refused) OnlinePickupNotice("This chest is unavailable.", Now());
        else if (outcome == Outcome::Opened) {
            lootcard::Card card = online_chest::Card(*g->content, ContentsOf(loot), received, totalSupplies, stored);
            line = online_chest::CardLine(card);
            PushLoot(0, std::move(card), Now());
        }
        RM_LOGI("online chest: %s epoch=%llu site=%u outcome=%u supplies=%lld item=%04X delivered=%u/%u%s%s%s",
                host ? "host" : "guest", static_cast<unsigned long long>(state.epoch), site,
                static_cast<unsigned>(outcome), static_cast<long long>(totalSupplies),
                static_cast<unsigned>(loot.item), received, loot.count, stored ? ", the rest in the storage" : "",
                line.empty() ? "" : "; its card: ", line.c_str());
    }

    // The host's line for a chest opened, either player's: what the run gave and why.
    static void ClaimNotice(int seat) {
        g->toasts.Push("P" + std::to_string(seat + 1) + " claimed a chest");
    }
    void Opened(int players, int seat, unsigned site, std::uint16_t held, const Loot& loot) {
        if (loot.outcome != Outcome::Opened) return;
        if (players > 2) {
            ++state.claims[seat];
            ClaimNotice(seat);
        }
        const rm::WeaponBaseDef* gun = loot.gunTier ? online_chest::GunOf(*g->content, loot.item) : nullptr;
        const rm::WeaponBaseDef* refined = loot.refinedItem ? online_chest::GunOf(*g->content, loot.refinedItem) : nullptr;
        const rm::WeaponBaseDef* inHand = held ? online_chest::GunOf(*g->content, held) : nullptr;
        RM_LOGI("online chest: host: player %d opened site %u holding %04X (%s): gun %s%s%s, refined %s%s%s%s", seat + 1, site,
                static_cast<unsigned>(held), inHand ? inHand->id.c_str() : "none",
                gun ? online_chest::TierName(loot.gunTier).c_str() : "none", gun ? " " : "", gun ? gun->id.c_str() : "",
                refined ? refined->id.c_str() : "none", refined ? " to " : "", refined ? online_chest::TierName(loot.refinedTier).c_str() : "",
                refined && inHand && refined != inHand ? " (not the gun in hand: maxed, or not the run's)" : "");
        if (loot.charm)
            RM_LOGI("online chest: host: player %d's %s made it hold a gun (their own chests count)", seat + 1,
                    online_chest::ChestCharmName(*g->content).c_str());
    }

    bool Host(online_run::HostSession& session, bool active, double now) {
        bool changed = false;
        for (int seat = 1; seat < session.Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            auto& answer = answers[seat - 1];
            const auto peer = netprobe::LatestChestRequest(state.epoch);
            if (!peer || peer->revision != answer.acknowledged + 1) continue;
            if (peer->kind == Kind::Finished) {
                if (active || session.ChestDeliveryPending(seat)) return false;
                answer.outcome = Outcome::Finished;
                answer.supplies = 0;
                answer.stored = false;
                answer.refinedItem = 0; answer.refinedTier = 0; answer.charm = false;
            } else if (peer->kind == Kind::Receipt) {
                const auto sale = session.SettleChestItem(seat, peer->site, peer->delivered, &answer.stored);
                if (!sale) return false;
                answer.supplies += *sale;
                answer.item = 0; answer.count = answer.receipt = 0;
                answer.gunTier = 0; answer.refinedItem = 0; answer.refinedTier = 0; answer.charm = false;  // the guest keeps its card's
            } else {
                const auto loot = session.OpenChestSite(seat, peer->site, now, peer->held);
                Opened(session.Seats(), seat, peer->site, peer->held, loot);
                if (const auto site = peer->site % heldForGuest.size(); heldForGuest[site]) {
                    // The guest's own chest answered: opened it is gone for good; else (locked, the guest down, the arena over)
                    // its statue stands again here as on the guest's PC.
                    heldForGuest[site] = false;
                    if (loot.outcome != Outcome::Opened) retryAt[site] = std::min(retryAt[site], now + 0.5);
                }
                if (loot.outcome != Outcome::Opened)
                    RM_LOGI("online chest: host: player %d's Open of site %u: outcome %u (1 opened, 2 locked, 3 already opened, 0 refused: "
                            "the guest down or the arena over)", seat + 1, static_cast<unsigned>(peer->site), static_cast<unsigned>(loot.outcome));
                answer.outcome = loot.outcome; answer.item = loot.item; answer.count = loot.count;
                answer.supplies = loot.supplies; answer.receipt = loot.count ? peer->revision : 0;
                answer.stored = false;
                answer.gunTier = loot.gunTier; answer.refinedItem = loot.refinedItem; answer.refinedTier = loot.refinedTier;
                answer.charm = loot.charm;
            }
            answer.acknowledged = peer->revision;
            if (!active) closingProgress = now;
            changed = true;
        }
        if (!localLoot && !requests.empty()) {
            localSite = requests.front(); requests.pop_front();
            const std::uint16_t held = heldAt[localSite % heldAt.size()];
            localLoot = session.OpenChestSite(0, localSite, now, held);
            Opened(session.Seats(), 0, localSite, held, *localLoot);
            grantSince = -1;
        }
        if (localLoot) {
            const auto got = Deliver(localSite, localLoot->item, localLoot->count, now);
            if (got) {
                if (*got < 0) return false;
                bool stored = false;
                const auto sale = localLoot->count ? session.SettleChestItem(0, localSite, *got, &stored) : std::optional<std::int64_t>{0};
                if (!sale) return false;
                Notice(localSite, *localLoot, *got, localLoot->supplies, *sale, stored);
                localLoot.reset();
            }
        }
        if (state.opened != session.OpenedChests()) { state.opened = session.OpenedChests(); changed = true; }
        if (changed) ++state.revision;
        if (changed || now >= nextSend) {
            nextSend = now + 0.75;
            for (int p = 0; p < session.Seats() - 1; ++p) {
                netprobe::PeerScope select(p);
                auto& answer = answers[p];
                answer.revision = state.revision;
                answer.opened = state.opened;
                answer.claims = state.claims;
                netprobe::SendChestState(answer);
            }
        }
        return true;
    }

    bool Guest(bool active, double now) {
        if (const auto received = netprobe::LatestChestState(state.epoch)) {
            const int players = netprobe::GroupSize();
            if (players > 2) {
                for (int seat = 0; seat < players && seat < 4; ++seat)
                    for (int n = state.claims[seat]; n < received->claims[seat]; ++n) ClaimNotice(seat);
            }
            state = *received;
        }
        if (pending && pending->revision == state.acknowledged) {
            if (pending->kind == Kind::Open) {
                const auto got = Deliver(pending->site, state.item, state.count, now);
                if (!got) return true;
                if (*got < 0) return false;
                const Loot loot = LootOf(state);
                if (state.receipt) {
                    guestLoot = loot;
                    pending = Request{state.epoch, state.acknowledged + 1, pending->site, Kind::Receipt,
                                      state.receipt, static_cast<std::uint32_t>(*got)};
                    nextSend = 0;
                } else {
                    Notice(pending->site, loot, *got, state.supplies);
                    pending.reset();
                }
            } else {
                if (pending->kind == Kind::Receipt) {
                    if (!guestLoot || state.supplies < guestLoot->supplies) return false;
                    Notice(pending->site, *guestLoot, pending->delivered, guestLoot->supplies, state.supplies - guestLoot->supplies,
                           state.stored);
                    guestLoot.reset();
                }
                pending.reset();
            }
        }
        if (!pending && !requests.empty()) {
            // The gun in this player's hands rides along: the chest's refine goes to it, as solo's does.
            pending = Request{state.epoch, state.acknowledged + 1, static_cast<std::uint8_t>(requests.front()), Kind::Open, 0, 0,
                              heldAt[requests.front() % heldAt.size()]};
            requests.pop_front();
            nextSend = 0; grantSince = -1;
        }
        if (!active && !pending && state.revision && state.sites && state.outcome != Outcome::Finished) {
            pending = Request{state.epoch, state.acknowledged + 1, 0, Kind::Finished};
            nextSend = 0;
        }
        if (pending && now >= nextSend) {
            netprobe::SendChestRequest(*pending);
            nextSend = now + 0.4;
        }
        return true;
    }

    bool Tick(OnlineExperimentalStartup& startup, bool active, double now) {
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        const auto* map = g->content->FindMapByStage(startup.stage);
        if (!map || (startup.host && !session)) return true;
        if (state.epoch != startup.epoch) {
            Clear(true);
            generation = g->matchGeneration; owner = startup.owner; stage = startup.stage; host = startup.host;
            state.epoch = startup.epoch;
            if (host) {
                state.revision = 1;
                state.sites = session->ChestSites();
                for (int p = 0; p < session->Seats() - 1; ++p) answers[p] = state;
            }
        }
        Collect(*map, active || closingProgress < 0, now); // pickups from the last simulation frame
        const auto acknowledged = state.acknowledged;
        const bool ok = host ? Host(*session, active, now) : Guest(active, now);
        if (!active && (closingProgress < 0 || acknowledged != state.acknowledged)) closingProgress = now;
        Place(*map, active && ok, now);
        return ok && !(closingProgress >= 0 && now - closingProgress > 20.0 && AwaitingDelivery());
    }
    bool AwaitingDelivery() const {
        if (host) {
            for (const auto& answer : answers)
                if (answer.receipt || (closingProgress >= 0 && answer.sites && answer.outcome != Outcome::Finished)) return true;
            return localLoot || !requests.empty();
        }
        return state.receipt || localLoot || pending || !requests.empty() ||
            (closingProgress >= 0 && (!state.revision || (state.sites && state.outcome != Outcome::Finished)));
    }
};
OnlineArenaChests g_onlineChests;
