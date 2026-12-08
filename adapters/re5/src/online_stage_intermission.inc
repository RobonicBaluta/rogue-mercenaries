// The native session remains live after clear. Each device owns its inventory;
// the existing Rogue HostSession owns the commands, supplies and route result.
class OnlineStageIntermission {
public:
    // `run`: the online run's first arena epoch (its guns' upgrade steps are counted per run).
    OnlineStageIntermission(std::uint64_t epoch, int generation, std::uint8_t local, std::uint8_t peer,
                            online_run::HostSession* session, int loadedStage, online_intermission::OwnerHeals& heals,
                            std::uint64_t run)
        : epoch_(epoch), run_(run), local_(local), session_(session), loadedStage_(loadedStage),
          inventory_(epoch, generation, local, peer, session != nullptr), heals_(heals) {}

    bool Tick(double now, const std::array<bool, 2>& ready) {
        if (!armed_) {
            if (!netprobe::ArmIntermissionExchange(epoch_)) return false;
            armed_ = true;
        }
        if (ready != ready_) { ready_ = ready; dirty_ = true; }
        if (!inventory_.Tick(now, ready_[1]) || !inventory_.ServiceOrganizer(now)) return false;
        return session_ ? TickHost(now) : TickGuest(now);
    }

    void RepeatTerminal(double now) {
        if (session_ && online_intermission::EndsSession(views_[1].phase) && now >= nextSend_) {
            nextSend_ = now + 1.0;
            netprobe::SendIntermissionView(views_[1]);
        }
    }

    // The host's own travel is armed (it captured its equipment for the next map): only then is the guest's readiness taken,
    // so a guest never leaves for a map the host cannot follow (2026-11-29: twice the host could not capture, the guest left
    // alone 2 s after its receipt and both runs ended).
    void HostTravelArmed() { hostTravelArmed_ = true; }

    // The guest captures its own equipment and arms native Duo replay before
    // acknowledging the destination. The host may then close the old match.
    bool MapReady(int stage, double now) {
        if (session_) return guestMapReady_;
        const auto view = netprobe::LatestIntermissionView();
        if (!view || view->epoch != epoch_ || view->phase != online_intermission::Phase::Chosen ||
            view->destination != stage) return false;
        if (mapRequest_ && view->acknowledged == mapRequest_ &&
            view->receipt == online_intermission::Receipt::Accepted) return true;
        if (view->acknowledged == UINT32_MAX || now < nextMapSend_) return false;
        mapRequest_ = view->acknowledged + 1;
        nextMapSend_ = now + 0.35;
        netprobe::SendIntermissionAction({epoch_, view->revision, mapRequest_, online_intermission::Kind::ReadyForMap,
                                         online_maps::WireCode(stage)});
        return false;
    }

private:
    struct Receipt {
        std::uint32_t request = 0;
        online_intermission::Receipt status = online_intermission::Receipt::None;
        std::string message;
        double healFraction = 0;
    };
    struct Purchase {
        std::uint32_t request = 0;
        std::uint32_t grant = 0;
        std::int64_t price = 0;  // what the shared wallet paid (refunded if the delivery is dropped)
        bool box = false;        // taken out of the team box (back in it if the delivery is dropped)
    };

    bool TickHost(double now) {
        for (int seat = 0; seat < 2; ++seat) {
            auto& purchase = purchases_[seat];
            if (!purchase) continue;
            const auto state = inventory_.Poll(seat);
            if (state == online_stage::Delivery::Failed) {
                // M11b A2: a dropped delivery gives its price back (a take from the team box goes back in it) and the shop goes on.
                if (!inventory_.TakeDropped(seat) || !(purchase->box ? ReturnToBox(seat, *purchase) : Refund(seat, *purchase))) return false;
                purchase.reset();
                continue;
            }
            if (state == online_stage::Delivery::Confirmed) {
                if (!session_->AcknowledgeGrants(seat, purchase->grant)) return false;
                Finish(seat, purchase->request, true, {});
                purchase.reset();
            }
        }
        if (dirty_ && !BuildViews(now)) return false;
        const auto local = g_onlineStageUiHost.ViewModel().PendingIntermissionAction();
        const auto guest = netprobe::LatestIntermissionAction();
        if (ready_[0] && !purchases_[0] && local && local->request > receipts_[0].request &&
            (!TakesFromCell(local->kind) || OwnCellStillThere(*local))) {
            if (!Apply(0, *local)) return false;
        }
        if (ready_[1] && !purchases_[1] && guest && guest->request > receipts_[1].request) {
            if (!Apply(1, *guest)) return false;
        }
        if (dirty_ && !BuildViews(now)) return false;
        // M11b B5: the host's own guns take their SHOP upgrades once no purchase of its own is being delivered.
        if (ready_[0] && !purchases_[0] && !g_onlineStageUiHost.ViewModel().PendingIntermissionAction())
            ApplyOnlineGunSteps(run_, views_[0]);
        if (ready_[1] && now >= nextSend_) {
            nextSend_ = now + 1.0;
            netprobe::SendIntermissionView(views_[1]);
        }
        return true;
    }

    bool TickGuest(double now) {
        const auto incoming = netprobe::LatestIntermissionView();
        if (incoming && incoming->revision > guestView_) {
            if (!ShowOwnerView(*incoming)) return false;
            guestView_ = incoming->revision;
            g_onlineStageUiHost.RequestRefresh();
        }
        auto action = g_onlineStageUiHost.ViewModel().PendingIntermissionAction();
        // M11b B5: the guest's guns take their SHOP upgrades once no purchase of its own is being delivered.
        if (incoming && !action && !netprobe::PendingInventoryCommand()) ApplyOnlineGunSteps(run_, *incoming);
        if (!action || !incoming || now < nextSend_) return true;
        if (action->kind == online_intermission::Kind::Purchase) {
            const auto end = incoming->rows.begin() + incoming->count;
            const auto row = std::find_if(incoming->rows.begin(), end, [&](const auto& entry) {
                return entry.kind == action->kind && entry.choice == action->choice;
            });
            bool doesNotFit = false;
            const auto grid = row == end ? std::nullopt : inventory_.GuestPurchaseGrid(action->request, *row, doesNotFit);
            if (!grid) {
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentPurchase(action->request, doesNotFit)) {
                    RM_LOGW("online shop: guest request %u not sent (%s); funds unchanged", action->request,
                            doesNotFit ? "item does not fit" : "inventory or offer unavailable");
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            action->inventoryRevision = action->request;
            action->buyerGrid = *grid;
        }
        if (action->kind == online_intermission::Kind::Take) {
            // M11b B5: an entry of the team box, planned against this grid as a purchase is (it must fit before the host
            // takes it out of the box).
            const auto end = incoming->box.begin() + incoming->boxCount;
            const auto entry = std::find_if(incoming->box.begin(), end, [&](const auto& e) { return e.id == action->choice; });
            bool doesNotFit = false;
            std::optional<online_inventory::Inventory> grid;
            if (entry != end) {
                online_intermission::Row row;
                row.gameItem = entry->item;
                row.quantity = entry->count;
                grid = inventory_.GuestPurchaseGrid(action->request, row, doesNotFit);
            }
            if (!grid) {
                const char* why = entry == end ? "Your partner took it first." : doesNotFit ? "There is no room for it in your inventory."
                                                                                            : "Your inventory could not be read. Try again.";
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentTake(action->request, why)) {
                    RM_LOGW("online box: guest request %u not sent (%s)", action->request, why);
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            action->inventoryRevision = action->request;
            action->buyerGrid = *grid;
        }
        if (TakesFromCell(action->kind) && !OwnCellStillThere(*action)) return true;
        nextSend_ = now + 1.0;
        netprobe::SendIntermissionAction(*action);
        return true;
    }

    bool ShowOwnerView(const online_intermission::View& view) {
        auto& model = g_onlineStageUiHost.ViewModel();
        // Capture the pending request before ShowIntermission clears its receipt.
        const auto pending = model.PendingIntermissionAction();
        if (!model.ShowIntermission(epoch_, local_, view)) return false;
        // How the route vote went, once, on both screens (the couch vote's notice).
        if (view.phase == online_intermission::Phase::Chosen && !toldChosen_ && !view.status.empty()) {
            toldChosen_ = true;
            g->toasts.Push(view.status);
            // The loading card of the map change plays the draw (the host is P1, its guest P2).
            SetOnlineVoteDraw(view.voteStages, session_ ? 0 : 1, view.destination);
        }
        if (pending && TakesFromCell(pending->kind) && view.acknowledged == pending->request &&
            view.receipt == online_intermission::Receipt::Accepted) {
            TakeOutOfCell(pending->choice, pending->buyerGrid[pending->choice], pending->kind == online_intermission::Kind::Store);
            g_onlineStageUiHost.RequestRefresh();
        }
        if (pending && pending->kind == online_intermission::Kind::Take && view.acknowledged == pending->request &&
            view.receipt == online_intermission::Receipt::Accepted) {
            RM_LOGI("online box: request %u taken out of the team box and delivered", pending->request);
            g->toasts.Push("Taken from the team box");
        }
        // Ascension's Short on herbs: the host's level heals less, so the guest's check uses that level's share.
        const rm::AscensionMods asc =
            rm::ResolveAscension(g->content->economy().ascension, online_sessions::HostLobbyAscension());
        return heals_.Observe(view, pending,
                              asc.heal_fraction >= 0.0 ? asc.heal_fraction : g->content->economy().shop.heal_fraction);
    }

    // The actions that take an item out of one of the player's cells once accepted: a sale, the team box's Store.
    static bool TakesFromCell(online_intermission::Kind kind) {
        return kind == online_intermission::Kind::Sell || kind == online_intermission::Kind::Store;
    }

    // A sale or a Store is sent (or, the host's, applied) only while the cell still holds what the player chose; otherwise
    // it is withdrawn and the player told (M11b B5).
    bool OwnCellStillThere(const online_intermission::Action& action) {
        OnlineInventoryLocalView view;
        const auto player = engine::LocalPlayer();
        const bool same = action.choice < online_inventory::kCells && ReadOnlineInventoryLocal(player, view) &&
                          view.cells[action.choice].item == action.buyerGrid[action.choice].item &&
                          view.cells[action.choice].count == action.buyerGrid[action.choice].count;
        if (!same && g_onlineStageUiHost.ViewModel().DeclineUnsentSale(action.request)) {
            RM_LOGW("online shop: %s request %u withdrawn (the cell changed before it was sent)",
                    action.kind == online_intermission::Kind::Store ? "team box" : "sale", action.request);
            g_onlineStageUiHost.RequestRefresh();
        }
        return same;
    }

    // The host paid for it, or keeps it in the team box: the item leaves the owner's grid (a gun or grenade in the hands lets
    // go first). Logged when the cell no longer holds it (the Naira stays paid; the box keeps its entry).
    static void TakeOutOfCell(std::uint8_t cell, const online_inventory::Cell& taken, bool stored) {
        const char* what = stored ? "put in the team box" : "sold";
        const auto grid = ReadGrid();
        if (cell >= grid.size()) return;
        const GridCell& c = grid[cell];
        if (!c.record || c.id != taken.item) {
            RM_LOGW("online shop: %s %04X but cell %u holds %04X now; nothing taken out", what, taken.item, cell + 1u, c.id);
            return;
        }
        std::string why;
        if (!FreeHands(c.record, why)) {
            RM_LOGW("online shop: %s %04X but the hands kept it (%s)", what, taken.item, why.c_str());
            return;
        }
        ClearSlot(c.record);
        RM_LOGI("online shop: %04X x%d taken out of cell %u (%s)", taken.item, c.count, cell + 1u, what);
        g->toasts.Push((stored ? "In the team box: " : "Sold ") + GridItemName(taken.item));
    }

    bool BuildViews(double now) {
        using namespace online_intermission;
        for (int seat = 0; seat < 2; ++seat) {
            if (!ready_[seat]) continue;
            auto next = RunView(*session_, seat, now, loadedStage_);
            if (!next) return false;
            auto& current = views_[seat];
            const auto& receipt = receipts_[seat];
            next->epoch = epoch_;
            next->revision = current.revision;
            next->acknowledged = receipt.request;
            next->receipt = receipt.status;
            next->healFraction = receipt.healFraction;
            if (!receipt.message.empty() && next->phase != Phase::Chosen && !online_intermission::EndsSession(next->phase))
                next->status = MenuText(receipt.message, kStatusLimit);
            if (*next == current) continue;
            if (next->revision == UINT32_MAX) return false;
            ++next->revision;
            if (!SameShopStock(current, *next)) stockSince_[seat] = next->revision;
            if (seat == 0) {
                if (!ShowOwnerView(*next)) return false;
                g_onlineStageUiHost.RequestRefresh();
            }
            current = std::move(*next);
            nextSend_ = 0.0;
        }
        dirty_ = false;
        return true;
    }

    bool Apply(int seat, const online_intermission::Action& action) {
        using namespace online_intermission;
        if (action.kind == Kind::ReadyForMap) {
            const auto& view = views_[seat];
            const auto arena = netprobe::GetArenaExchangeStatus();
            const bool replay = view.destination != loadedStage_ || (arena.hasSnapshot && !arena.snapshotStale &&
                                arena.snapshot.epoch == epoch_ && arena.snapshot.fallenSeats);
            const bool valid = seat == 1 && action.epoch == epoch_ && action.viewRevision == view.revision &&
                view.phase == Phase::Chosen && view.destination == online_maps::FromWire(action.choice) && replay &&
                online_maps::Supported(view.destination) && session_->ResolvedRouteVote().has_value();
            const bool accepted = valid && hostTravelArmed_;
            if (valid && !hostTravelArmed_) {
                static int told = 0;
                if (told++ < 6) RM_LOGI("online map: the guest is ready for %s; its receipt waits for the host's own capture", online_maps::Name(view.destination));
            }
            guestMapReady_ |= accepted;
            Finish(seat, action.request, accepted, {});
            return true;
        }
        if (action.kind == Kind::Sell) {
            // M11b B5: a sale from the seller's ORGANIZE; the seller takes the item out once this is accepted.
            if (!AllowsSell(views_[seat], action)) {
                Finish(seat, action.request, false, "That item cannot be sold now.");
                return true;
            }
            const auto& cell = action.buyerGrid[action.choice];
            const auto paid = session_->Sell(seat, MakeItemId(RecordItemId(cell.item)), cell.count);
            if (!paid) {
                Finish(seat, action.request, false, "That item cannot be sold.");
                return true;
            }
            RM_LOGI("online shop: seat=%d sold %04X x%u (cell %u) for %lld Naira", seat, cell.item, cell.count,
                    static_cast<unsigned>(action.choice) + 1, static_cast<long long>(*paid));
            Finish(seat, action.request, true, {});
            return true;
        }
        if (action.kind == Kind::Store) {
            // M11b B5, the team box (the user's pick "one team storage"): kept for both players; the owner takes the item out
            // of its grid once this is accepted.
            if (!AllowsStore(views_[seat], action)) {
                Finish(seat, action.request, false, "Only ammo, healing items and grenades go in the team box.");
                return true;
            }
            const auto& cell = action.buyerGrid[action.choice];
            const auto id = session_->StoreInBox(seat, cell.item, cell.count);
            if (!id) {
                Finish(seat, action.request, false, "The team box is full.");
                return true;
            }
            RM_LOGI("online box: seat=%d put %04X x%u (cell %u) in the team box, entry %u", seat, cell.item, cell.count,
                    static_cast<unsigned>(action.choice) + 1, static_cast<unsigned>(*id));
            Finish(seat, action.request, true, {});
            return true;
        }
        if (action.kind == Kind::Take) {
            // The entry goes to the taker as a purchase does (it must fit first); a delivery that fails puts it back.
            if (!AllowsTake(views_[seat], action)) {
                Finish(seat, action.request, false, "That choice changed. Select it again.");
                return true;
            }
            const auto entry = session_->BoxEntry(action.choice);
            if (!entry) {
                Finish(seat, action.request, false, "Your partner took it first.");
                return true;
            }
            if (!inventory_.CanPurchase(seat, action, rm::ItemGrant{entry->item, entry->count, "team_box"})) {
                Finish(seat, action.request, false, "There is no room for it in your inventory.");
                return true;
            }
            const auto batch = session_->TakeFromBox(seat, action.choice);
            if (!batch) {
                Finish(seat, action.request, false, "Wait for your last choice to finish, then take it.");
                return true;
            }
            RM_LOGI("online box: seat=%d takes entry %u (%04X x%d) out of the team box", seat, static_cast<unsigned>(action.choice),
                    static_cast<unsigned>(entry->item), entry->count);
            const Purchase taken{action.request, batch->revision, 0, true};
            if (!inventory_.Begin(seat, action.inventoryRevision, *batch)) return ReturnToBox(seat, taken);
            purchases_[seat] = taken;
            dirty_ = true;  // the box changed for both players
            return true;
        }
        if (!AllowsAction(views_[seat], action, stockSince_[seat])) {
            Finish(seat, action.request, false, "That choice changed. Select it again.");
            return true;
        }
        if (action.kind == Kind::Purchase) {
            const auto grant = session_->PreviewShopItem(seat, action.choice);
            if (!grant || !inventory_.CanPurchase(seat, action, *grant)) {
                Finish(seat, action.request, false, "The item could not fit in your current inventory.");
                return true;
            }
        }
        const auto revision = session_->NextCommandRevision(seat);
        if (!revision) return false;
        const auto waiting = action.kind == Kind::ChooseElement ? session_->PendingElementChoice(seat) : std::nullopt;
        std::string chosenTitle;
        for (std::size_t i = 0; i < views_[seat].count; ++i)
            if (views_[seat].rows[i].kind == action.kind && views_[seat].rows[i].choice == action.choice) chosenTitle = views_[seat].rows[i].title;
        const std::int64_t balanceBefore = session_->controller() ? session_->controller()->state().supplies.balance() : 0;
        const auto result = session_->ApplyCommand({seat, *revision, CommandFor(action.kind), action.choice});
        if (!result.status.ok()) {
            Finish(seat, action.request, false, result.status.message);
            return true;
        }
        if (action.kind == Kind::Purchase) {
            const auto batch = session_->PendingGrantsForSeat(seat);
            if (!batch) return false;
            const std::int64_t price = std::max<std::int64_t>(0, balanceBefore - session_->controller()->state().supplies.balance());
            const Purchase bought{action.request, batch->revision, price};
            if (!inventory_.Begin(seat, action.inventoryRevision, *batch)) return Refund(seat, bought);  // M11b A2
            purchases_[seat] = bought;
            dirty_ = true; // publish the shared debit even while the buyer confirms delivery
        } else {
            Finish(seat, action.request, true, {}, result.healFraction);
            if (action.kind == Kind::Upgrade) {
                RM_LOGI("online shop: seat=%d bought \"%s\" for %lld Naira", seat, chosenTitle.c_str(),
                        static_cast<long long>(balanceBefore - session_->controller()->state().supplies.balance()));
            }
            if (action.kind == Kind::ChooseElement && waiting) {
                const auto gun = session_->SeatWeapon(seat, waiting->instance_id);
                const auto element = gun && !gun->elements.empty() ? std::optional{gun->elements.front()} : std::nullopt;
                const auto* def = element ? g->content->FindElement(*element, waiting->evolved) : nullptr;
                RM_LOGI("online element: seat=%d's %s gets %s (%s%s)", seat, waiting->base_id.c_str(),
                        element ? std::string(rm::ElementName(*element)).c_str() : "none",
                        action.choice == kRandomElement ? "random" : "chosen", waiting->evolved ? ", evolved" : "");
                if (seat == 0 && def) g->toasts.Push(def->name + (action.choice == kRandomElement ? " (random)" : ""));
            }
            if (action.kind == Kind::VoteRoute && session_->ResolvedRouteVote()) {
                // Both votes and how they settled (2026-11-30: the user's "host always has last word"; nothing said who chose what).
                const auto p1 = session_->RouteVoteForSeat(0), p2 = session_->RouteVoteForSeat(1);
                RM_LOGI("online intermission: both route votes resolved, stage=%d (P1 voted choice %d, P2 choice %d: %s, choice %d goes)",
                        session_->controller()->PlannedMapKey(), p1 ? *p1 + 1 : 0, p2 ? *p2 + 1 : 0,
                        p1 == p2 ? "agreed" : "split, drawn at random", *session_->ResolvedRouteVote() + 1);
            }
        }
        return true;
    }

    // A purchase whose delivery could not start or finish: its price back, its batch closed, the buyer told (M11b A2).
    bool Refund(int seat, const Purchase& purchase) {
        if (!session_->RefundShopGrants(seat, purchase.grant, purchase.price)) return false;
        RM_LOGI("online intermission: seat=%d request=%u not delivered, %lld Naira back", seat, purchase.request,
                static_cast<long long>(purchase.price));
        Finish(seat, purchase.request, false, "The item could not be delivered. Your Naira was refunded.");
        return true;
    }

    // A take from the team box whose delivery could not start or finish: the item back in the box, the taker told.
    bool ReturnToBox(int seat, const Purchase& taken) {
        if (!session_->ReturnBoxGrants(seat, taken.grant)) return false;
        RM_LOGI("online box: seat=%d request=%u not delivered; back in the team box", seat, taken.request);
        Finish(seat, taken.request, false, "It could not be delivered. It is back in the team box.");
        return true;
    }

    void Finish(int seat, std::uint32_t request, bool accepted, std::string message, double healFraction = 0) {
        receipts_[seat] = {request, accepted ? online_intermission::Receipt::Accepted : online_intermission::Receipt::Refused,
                           std::move(message), healFraction};
        dirty_ = true;
        RM_LOGI("online intermission: seat=%d request=%u %s", seat, request, accepted ? "accepted" : "refused");
    }

    const std::uint64_t epoch_;
    const std::uint64_t run_;
    const std::uint8_t local_;
    online_run::HostSession* const session_;
    const int loadedStage_;
    OnlineIntermissionInventory inventory_;
    online_intermission::OwnerHeals& heals_;
    std::array<online_intermission::View, 2> views_{};
    std::array<std::uint32_t, 2> stockSince_{};
    std::array<Receipt, 2> receipts_{};
    std::array<std::optional<Purchase>, 2> purchases_{};
    std::array<bool, 2> ready_{};
    std::uint32_t guestView_ = 0;
    double nextSend_ = 0.0;
    bool armed_ = false;
    bool dirty_ = true;
    bool guestMapReady_ = false;
    bool hostTravelArmed_ = false;
    bool toldChosen_ = false;
    std::uint32_t mapRequest_ = 0;
    double nextMapSend_ = 0;
};
