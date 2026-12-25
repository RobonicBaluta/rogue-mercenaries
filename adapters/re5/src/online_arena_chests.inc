// Called on the game thread with the run mutex. Only the host rolls the run's real chest.
// The network identifies a surveyed map site. Each machine owns its statue and local inventory.
struct OnlineArenaChests {
    using State = online_chest::State;
    using Request = online_chest::Request;
    using Kind = online_chest::Kind;
    using Outcome = online_chest::Outcome;
    using Loot = online_run::HostSession::ChestLoot;
    State state{};
    std::optional<Request> pending;
    std::optional<Loot> localLoot;
    std::optional<Loot> guestLoot;
    unsigned localSite = 0;
    int generation = -1;
    bool host = false;
    bool ownWallets = false;  // each player has their own Naira (the host's heartbeat says so)
    std::uintptr_t owner = 0;
    int stage = 0;
    std::array<std::uintptr_t, 64> statues{};
    std::array<double, 64> retryAt{};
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
            std::uintptr_t unit = 0;
            float pos[3]{};
            if (!TakeTimeBonusPosition(pos, &unit) || !active || !unit) continue;
            const auto found = std::find(statues.begin(), statues.end(), unit);
            if (found == statues.end()) {
                // The Signal Flare's crate (online_flare_drive.inc), a supply crate's (online_supply_drive.inc), or nothing of ours.
                if (NemesisCaseBroken(unit, pos, now)) continue;  // Nemesis' supply case (nemesis_fight.inc)
                if (!OnlineFlareCrateBroken(unit, now)) (void)OnlineSupplyBroken(unit, now);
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
            if (!(state.opened & (UINT64_C(1) << site))) requests.push_back(site);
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
        auto total = [&](const OnlineInventoryLocalView& view) -> std::optional<int> {
            int units = 0;
            for (std::size_t i = 0; i < view.allRecords.size(); ++i) {
                if (!view.allRecords[i] || view.allIds[i] != item) continue;
                int n = 0;
                if (!SafeRead(view.allRecords[i] + re5::off::kSlotCount, n) || n < 0 ||
                    n > online_inventory::kMaxCount) return std::nullopt;
                units += n;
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

    void Notice(unsigned site, const Loot& loot, std::uint32_t received, std::int64_t totalSupplies, bool stored = false) const {
        const auto outcome = loot.outcome;
        // With own wallets a chest's Naira is split between the two players: the card says this one's part.
        if (ownWallets) totalSupplies = (totalSupplies + 1) / 2;
        // The chest card (the QoL Ideas workshop, 2026-12-14): this PC's opener's, as offline; the partner's chests later.
        if (outcome == Outcome::Locked) PushLoot(0, LockedCard(), Now());
        else if (outcome == Outcome::AlreadyOpened) OnlinePickupNotice("Your partner opened that chest.", Now());
        else if (outcome == Outcome::Refused) OnlinePickupNotice("This chest is unavailable.", Now());
        else if (outcome == Outcome::Opened) {
            lootcard::Card card;
            card.title = "CHEST";
            if (received) {
                for (const auto& e : g->content->loadouts().equipment) {
                    if (e.game_item != loot.item) continue;
                    card.parts.push_back(EquipmentPart(e.id, e.name, static_cast<int>(received)));
                    break;
                }
            }
            if (totalSupplies > 0) card.parts.push_back(NairaPart(totalSupplies));
            if (received < loot.count) card.note = std::to_string(loot.count - received) + (stored ? " IN YOUR STORAGE" : " SOLD");
            PushLoot(0, std::move(card), Now());
        }
        RM_LOGI("online chest: %s epoch=%llu site=%u outcome=%u supplies=%lld item=%04X delivered=%u/%u%s",
                host ? "host" : "guest", static_cast<unsigned long long>(state.epoch), site,
                static_cast<unsigned>(outcome), static_cast<long long>(totalSupplies),
                static_cast<unsigned>(loot.item), received, loot.count, stored ? ", the rest in the storage" : "");
    }

    bool Host(online_run::HostSession& session, bool active, double now) {
        bool changed = false;
        if (const auto peer = netprobe::LatestChestRequest(state.epoch);
            peer && peer->revision == state.acknowledged + 1) {
            if (peer->kind == Kind::Finished) {
                if (active || session.ChestDeliveryPending(1)) return false;
                state.outcome = Outcome::Finished;
                state.supplies = 0;
                state.stored = false;
            } else if (peer->kind == Kind::Receipt) {
                const auto sale = session.SettleChestItem(1, peer->site, peer->delivered, &state.stored);
                if (!sale) return false;
                state.supplies += *sale;
                state.item = 0; state.count = state.receipt = 0;
            } else {
                const auto loot = session.OpenChestSite(1, peer->site, now);
                state.outcome = loot.outcome; state.item = loot.item; state.count = loot.count;
                state.supplies = loot.supplies; state.receipt = loot.count ? peer->revision : 0;
                state.stored = false;
            }
            state.acknowledged = peer->revision;
            changed = true;
        }
        if (!localLoot && !requests.empty()) {
            localSite = requests.front(); requests.pop_front();
            localLoot = session.OpenChestSite(0, localSite, now);
            grantSince = -1;
        }
        if (localLoot) {
            const auto got = Deliver(localSite, localLoot->item, localLoot->count, now);
            if (got) {
                if (*got < 0) return false;
                bool stored = false;
                const auto sale = localLoot->count ? session.SettleChestItem(0, localSite, *got, &stored) : std::optional<std::int64_t>{0};
                if (!sale) return false;
                Notice(localSite, *localLoot, *got, localLoot->supplies + *sale, stored);
                localLoot.reset();
            }
        }
        if (state.opened != session.OpenedChests()) { state.opened = session.OpenedChests(); changed = true; }
        if (changed) ++state.revision;
        if (changed || now >= nextSend) {
            nextSend = now + 0.75;
            netprobe::SendChestState(state);
        }
        return true;
    }

    bool Guest(bool active, double now) {
        if (const auto received = netprobe::LatestChestState(state.epoch)) state = *received;
        if (pending && pending->revision == state.acknowledged) {
            if (pending->kind == Kind::Open) {
                const auto got = Deliver(pending->site, state.item, state.count, now);
                if (!got) return true;
                if (*got < 0) return false;
                Loot loot{state.outcome, state.item, state.count, state.supplies};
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
                    Notice(pending->site, *guestLoot, pending->delivered, state.supplies, state.stored);
                    guestLoot.reset();
                }
                pending.reset();
            }
        }
        if (!pending && !requests.empty()) {
            pending = Request{state.epoch, state.acknowledged + 1, static_cast<std::uint8_t>(requests.front())};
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
            if (host) { state.revision = 1; state.sites = session->ChestSites(); }
        }
        Collect(*map, active || closingProgress < 0, now); // pickups from the last simulation frame
        // Kept from the fight: the arena's numbers are gone once it is won, and a chest broken with the last kill settles after.
        if (const auto hud = OnlineCombatHud()) ownWallets = hud->guestSupplies.has_value();
        const auto acknowledged = state.acknowledged;
        const bool ok = host ? Host(*session, active, now) : Guest(active, now);
        if (!active && (closingProgress < 0 || acknowledged != state.acknowledged)) closingProgress = now;
        Place(*map, active && ok, now);
        return ok && !(closingProgress >= 0 && now - closingProgress > 20.0 && AwaitingDelivery());
    }
    bool AwaitingDelivery() const {
        return state.receipt || localLoot || pending || !requests.empty() ||
            (closingProgress >= 0 && (!state.revision || (state.sites && state.outcome != Outcome::Finished)));
    }
};
OnlineArenaChests g_onlineChests;
