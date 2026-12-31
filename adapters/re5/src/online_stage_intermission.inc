// "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote"): stops passed since the last
// arena (each counts as its layer's arena: ContinueOnlineArena adds them), and solo's hand-over (mod.cpp).
int g_onlineStopArenas = 0;
// A "?" stop's Credits online (2026-12-20, The Champion: its fight's 30, its lair's 15): each PC notes the settled stop's,
// its fight's prize held until that fight's arena is cleared, and banks them with the arena after the stop
// (CheckpointOnlineArena: OnlineArenaEarnings::stop_credits, which the profile checks against the stops' own amounts).
struct OnlineStopCredits {
    std::uint64_t run = 0;      // the online run's first epoch they belong to
    int arena = 0;              // the arena they are banked with: the next one after the stop
    std::int64_t now = 0;       // paid at the stop
    std::int64_t onClear = 0;   // its fight's prize, paid if its arena is cleared
};
OnlineStopCredits g_onlineStopCredits;
// A fight-less stop's place in this PC's record of the run (2026-12-21; online_stage_engine_runtime.inc): `arena`, the number
// the core's run gave it, so the arenas after it are recorded in order.
void RecordOnlineStopArena(std::uint64_t run, int arena);
void CountOnlineStopTaken(std::uint64_t run, int arena);  // Wanderer online (the same file)
int TakeAmmo(std::uint32_t ammo, int want);
// The test guide sees each view this machine shows (test_guide.inc: the "?" stops' proofs, the Online: The Next Level
// workshop, T6 "desk").
void TestGuideSawView(const online_intermission::View& view, bool host);

bool OnlineRunWentOn();  // this match's run came from a save (online_stage_engine_runtime.inc)

// What this PC's player's own storage held in the last shop view of the run (item -> how many): what came in by itself is told.
struct OnlineKeptSeen {
    std::uint64_t run = 0;
    std::map<std::uint32_t, int> counts;
};
OnlineKeptSeen g_onlineKeptSeen;

// The native session remains live after clear. Each device owns its inventory;
// the existing Rogue HostSession owns the commands, supplies and route result.
class OnlineStageIntermission {
public:
    // `run`: the online run's first arena epoch (its guns' upgrade steps are counted per run).
    OnlineStageIntermission(std::uint64_t epoch, int generation, std::uint8_t local, std::uint8_t peer,
                            online_run::HostSession* session, int loadedStage, online_intermission::OwnerHeals& heals,
                            std::uint64_t run)
        : epoch_(epoch), run_(run), local_(local), session_(session), loadedStage_(loadedStage),
          inventory_(epoch, generation, local, peer, session != nullptr), heals_(heals) {
        // Stops passed count at the next arena (ContinueOnlineArena), which comes before any intermission after it: one left
        // here is an ended run's.
        g_onlineStopArenas = 0;
        // The online pool's stops left out, said once on each machine (from its own content: the same on both).
        static bool told = false;
        if (!told && g && g->content) {
            told = true;
            // The host's: its run's own pool (its allowlist and map pool decide the fights); the guest's: as its own settings
            // would have it.
            std::vector<std::pair<std::string, std::string>> out;
            std::size_t in = 0;
            if (session_ && session_->controller()) {
                out = session_->controller()->StopsLeftOut();
                in = session_->controller()->Stops().stops.size();
            } else {
                const rm::OnlineLimits limits{OnlineEnemyClasses(), OnlineRoutePool()};
                in = rm::OnlineStops(*g->content, g->content->stops(), &out, &limits).stops.size();
            }
            RM_LOGI("online stop: %zu of %zu stops can come up online (%s)", in, g->content->stops().stops.size(),
                    session_ ? "the host's run" : "this PC's settings");
            for (const auto& [id, why] : out) RM_LOGI("online stop: \"%s\" left out online: %s", id.c_str(), why.c_str());
        }
    }
    ~OnlineStageIntermission() {
        // A player left at the stop (M11b B9): the run goes on later from its last save, before the arena ahead of the stop;
        // the same stop comes back with the same choices and the same roll (its own streams).
        if (lastPhase_ == online_intermission::Phase::Stop) {
            if (session_) session_->StopVoteAbandoned();
            RM_LOGI("online stop: left at the stop before it was settled; the votes are dropped (a continued run meets it again)");
        }
    }

    bool Tick(double now, const std::array<bool, 4>& ready) {
        const int links = session_ ? session_->Seats() - 1 : 1;
        if (ready != ready_) { ready_ = ready; dirty_ = true; }
        for (int p = 0; p < links; ++p) {
            netprobe::PeerScope select(p);
            if (!armed_ && !netprobe::ArmIntermissionExchange(epoch_)) return false;
            if (!inventory_.Tick(now, ready_[p + 1])) return false;
        }
        armed_ = true;
        if (!inventory_.ServiceOrganizer(now)) return false;
        return session_ ? TickHost(now) : TickGuest(now);
    }

    void RepeatTerminal(double now) {
        if (!session_) return;
        for (int seat = 1; seat < session_->Seats(); ++seat)
            if (online_intermission::EndsSession(views_[seat].phase)) SendView(now, seat);
    }

    // A one-use gun of the run (the rocket launcher, weapons.json "restocks") back in this PC's player's bag as soon as the arena
    // is cleared, as solo's RestockAtClear (desk next-things-for-online, G, 2026-12-28): SHOP and ORGANIZE show it and can sell
    // it. Once an intermission: when this player's reward is in (`ownShopReady`), before this PC's first shop, storage or stop
    // request (a request goes with the bag as it was read then; nothing changes it under one), never with a chest's delivery on
    // its way (`bagBusy`) nor after the run's last arena. The travel's restock (online_restock.h) stays: it finds the gun in the
    // bag and leaves it, or puts it in when this could not. The host's guns from its session, the guest's from the view.
    void RestockAtClear(bool ownShopReady, bool bagBusy, bool runOver) {
        if (restocked_ || !ownShopReady || bagBusy) return;
        if (runOver || !inventory_.OwnBagIdle()) {
            restocked_ = true;
            RM_LOGI("online restock: %s: not at the clear (%s): the next arena's start puts it back, as before", session_ ? "host" : "guest",
                    runOver ? "the run is over" : "a shop request came first");
            return;
        }
        std::vector<std::uint16_t> guns;
        if (session_) {
            for (const std::int64_t item : session_->RestockWeaponItems(0))
                if (!session_->KeepsGun(0, item)) guns.push_back(static_cast<std::uint16_t>(RecordItemId(static_cast<std::uint32_t>(item))));
        } else {
            const auto view = netprobe::LatestIntermissionView();
            if (!view || view->epoch != epoch_ || !g->content) return;  // its guns come with the host's first view
            guns = online_restock::Guns(*g->content, *view);
        }
        // Each gun once; one whose bag cannot be touched now waits for the next tick (OnlineRestockOneAtClear), the travel's
        // restock behind it when the shop opens first.
        bool waiting = false;
        for (const std::uint16_t item : guns) {
            if (std::find(restockedGuns_.begin(), restockedGuns_.end(), item) != restockedGuns_.end()) continue;
            if (OnlineRestockOneAtClear(item, session_ ? "host" : "guest")) restockedGuns_.push_back(item);
            else waiting = true;
        }
        if (!waiting) restocked_ = true;
    }

    // The host's own travel is armed (it captured its equipment for the next map): only then is the guest's readiness taken,
    // so a guest never leaves for a map the host cannot follow (2026-11-29: twice the host could not capture, the guest left
    // alone 2 s after its receipt and both runs ended).
    void HostTravelArmed() { hostTravelArmed_ = true; }

    // Group guests wait for this receipt before starting their native replay fallback. Release
    // them together only after the host has stored the same destination in its own profile.
    void ReleaseTravelReceipts() {
        if (!session_ || !AllTravelReady()) return;
        for (int i = 1; i < session_->Seats(); ++i)
            if (travelRequests_[i] > receipts_[i].request) Finish(i, travelRequests_[i], true, {});
    }

    // The guest captures its own equipment and arms native Duo replay before
    // acknowledging the destination. The host may then close the old match.
    bool MapReady(int stage, double now) {
        if (session_) return AllTravelReady();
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

    std::array<int, 24> previousTaker{};
private:
    bool AllTravelReady() const {
        return std::all_of(travelRequests_.begin() + 1, travelRequests_.begin() + session_->Seats(),
                           [](std::uint32_t request) { return request != 0; });
    }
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
        bool stop = false;       // an item from a "?" stop (2026-12-09): no request; a drop goes to the storage, the box or the Naira
        bool kept = false;       // taken out of the player's own storage (still in it if the delivery is dropped)
        int oldSlot = -1;
    };

    // A native disconnect tears down the exchange. Retain the host's accepted
    // ballots separately from the saved wallet. Replay only at the identical
    // fork, after the shopping seats are eligible, through the normal command.
    std::string loadedFork_;
    std::array<int,4> oldBallot_{-1,-1,-1,-1};
    std::string Fork() {
        if (!run_ || !session_ || session_->Seats() < 3 || !session_->controller()) return {};
        const auto& state = session_->controller()->state();
        if (state.route_choices.empty()) return {};
        nlohmann::json key = {run_,g->onlineWave.arenaNumber,state.stops_met.size(),session_->Seats()};
        for (int i=0;i<session_->Seats();++i) {
            const auto player = session_->SeatPlayer(i);
            if (!player) return {};
            key.push_back({player->character,player->skin});
        }
        for (const auto& route : state.route_choices)
            key.push_back({route.route_id,route.curse_perk_id,route.map_key,route.node});
        return key.dump();
    }
    void KeepVotes(const std::string& key, const std::array<int,4>& votes) {
        if (key.empty()) return;
        auto& pending = oldBallot_;
        if (loadedFork_ != key) { pending.fill(-1); loadedFork_ = key; }
        for (int i=0;i<session_->Seats();++i) if (votes[i]>=0) pending[i] = votes[i];
        WriteSeasonLines(ShopFile(L"group_route.txt"),{key,nlohmann::json(pending).dump()});
    }
    void RejoinVote() {
        if (session_->Seats()<3 || session_->phase()!=rm::Phase::RouteSelection || session_->ResolvedRouteVote()) return;
        const auto key = Fork();
        if (key.empty() || key == loadedFork_) return;
        loadedFork_ = key;
        oldBallot_.fill(-1);
        const auto lines = ReadShopLines(ShopFile(L"group_route.txt"));
        if (lines.size()!=2 || lines[0]!=key) return;
        const auto values = nlohmann::json::parse(lines[1],nullptr,false);
        if (!values.is_array() || values.size()!=4) return;
        for (int i=0;i<session_->Seats();++i) {
            if (!values[i].is_number_integer() || values[i] < -1 || values[i] >= session_->controller()->state().route_choices.size()) return;
        }
        for (int i=0;i<session_->Seats();++i) {
            const int pick = values[i].get<int>();
            const auto revision = session_->NextCommandRevision(i);
            if (!revision || pick<0 || session_->RouteVoteForSeat(i)) continue;
            const auto result = session_->ApplyCommand({i,*revision,online_run::CommandKind::VoteRoute,static_cast<std::uint32_t>(pick)});
            if (!result.status.ok()) continue;
            oldBallot_[i]=pick;
            dirty_ = true;
            if (session_->phase()!=rm::Phase::RouteSelection || session_->ResolvedRouteVote()) break;
        }
    }

    bool TickHost(double now) {
        RejoinVote();
        for (int seat = 0; seat < session_->Seats(); ++seat) {
            auto& purchase = purchases_[seat];
            if (!purchase) continue;
            netprobe::PeerScope select(seat ? seat - 1 : 0);
            const auto state = inventory_.Poll(seat);
            if (purchase->stop) {
                if (!ServiceStopDelivery(seat, *purchase, state)) return false;
                if (state != online_stage::Delivery::Pending) purchase.reset();
                continue;
            }
            if (state == online_stage::Delivery::Failed) {
                // M11b A2: a dropped delivery gives its price back (a take from the team box goes back in it) and the shop goes on.
                if (!inventory_.TakeDropped(seat) || !(purchase->kept  ? StaysKept(seat, *purchase)
                                                       : purchase->box ? ReturnToBox(seat, *purchase) : Refund(seat, *purchase))) return false;
                purchase.reset();
                continue;
            }
            if (state == online_stage::Delivery::Confirmed) {
                if (!session_->AcknowledgeGrants(seat, purchase->grant)) return false;
                if (purchase->box && purchase->oldSlot >= 0 && purchase->oldSlot < 24)
                    previousTaker[purchase->oldSlot] = seat + 1;
                Finish(seat, purchase->request, true, {});
                purchase.reset();
            }
        }
        // What a stop gives each player, one item at a time (2026-12-09).
        for (int seat = 0; seat < session_->Seats(); ++seat) {
            netprobe::PeerScope select(seat ? seat - 1 : 0);
            if (ready_[seat] && !purchases_[seat] && !StartStopDelivery(seat)) return false;
        }
        if (dirty_ && !BuildViews(now)) return false;
        const auto local = g_onlineStageUiHost.ViewModel().PendingIntermissionAction();
        if (ready_[0] && !purchases_[0] && local && local->request > receipts_[0].request &&
            (!TakesFromCell(local->kind) || OwnCellStillThere(*local))) {
            if (!Apply(0, *local)) return false;
        }
        for (int seat = 1; seat < session_->Seats(); ++seat) {
            if (!ready_[seat] || purchases_[seat]) continue;
            netprobe::PeerScope select(seat - 1);
            const auto guest = netprobe::LatestIntermissionAction();
            if (guest && guest->request > receipts_[seat].request && !Apply(seat, *guest)) return false;
        }
        if (dirty_ && !BuildViews(now)) return false;
        // M11b B5: the host's own guns take their SHOP upgrades once no purchase of its own is being delivered.
        if (ready_[0] && !purchases_[0] && !g_onlineStageUiHost.ViewModel().PendingIntermissionAction())
            ApplyOnlineGunSteps(run_, views_[0]);
        for (int seat = 1; seat < session_->Seats(); ++seat) if (ready_[seat]) SendView(now, seat);
        return true;
    }

    // The guest's view (online_wire::Repeat): its 8 packets are more than half of what RE5 keeps for the partner, and a bad
    // link sends as few as 4 a second.
    void SendView(double now, int seat) {
        netprobe::PeerScope select(seat - 1);
        auto& repeat = repeats_[seat];
        if (repeat.Due(now)) repeat.Said(now, netprobe::SendIntermissionView(views_[seat]));
    }

    // Same P1/P2 order on both machines. Compare a guest's complete view with the host's
    // copy of that revision, even when the network skipped an intermediate purchase.
    static void LogPairWallets(const online_intermission::View& view, int seat, const char* side) {
        if (view.players != 2 || !view.ownWallets) return;
        RM_LOGI("online pair: epoch=%llu %s view=P%d rev=%u P1=%llu P2=%llu Naira gifts=%u",
                static_cast<unsigned long long>(view.epoch), side, seat + 1, view.revision,
                static_cast<unsigned long long>(seat ? view.partnerSupplies : view.supplies),
                static_cast<unsigned long long>(seat ? view.supplies : view.partnerSupplies), static_cast<unsigned>(view.gifts));
    }

    bool TickGuest(double now) {
        const auto incoming = netprobe::LatestIntermissionView();
        if (incoming && incoming->revision > guestView_) {
            const auto group = netprobe::CurrentGroup();
            if (incoming->players != group.players || (!group.Pair() && incoming->recipient != group.localRunSeat)) return false;
            if (!ShowOwnerView(*incoming)) return false;
            LogPairWallets(*incoming, 1, "guest");
            guestView_ = incoming->revision;
            g_onlineStageUiHost.RequestRefresh();
        }
        auto action = g_onlineStageUiHost.ViewModel().PendingIntermissionAction();
        // M11b B5: the guest's guns take their SHOP upgrades once no purchase of its own is being delivered.
        if (incoming && !action && !netprobe::PendingInventoryCommand()) ApplyOnlineGunSteps(run_, *incoming);
        if (!action || (sentTake_ && (sentTake_->epoch != action->epoch || sentTake_->request != action->request))) sentTake_.reset();
        if (sentTake_ && incoming && now >= nextSend_) {
            // The host may have taken it out of the box and still be waiting for our inventory receipt.
            nextSend_ = now + 1.0;
            netprobe::SendIntermissionAction(*sentTake_);
            return true;
        }
        if (!action || !incoming || now < nextSend_) return true;
        if (action->kind == online_intermission::Kind::Purchase) {
            const auto end = incoming->rows.begin() + incoming->count;
            const auto row = std::find_if(incoming->rows.begin(), end, [&](const auto& entry) {
                return entry.kind == action->kind && entry.choice == action->choice;
            });
            bool doesNotFit = false;
            const char* refused = nullptr;
            // One sent for the storage is sent again as it was, whatever the bag says now: the host may have paid for it already.
            const bool sentKept = keptPurchase_ == action->request;
            const auto grid = sentKept || row == end ? std::nullopt : inventory_.GuestPurchaseGrid(action->request, *row, doesNotFit, &refused);
            // No room in the bag: into this player's own storage, as solo (sent without a grid); the host says when that is full.
            const bool toStorage = sentKept || (!grid && doesNotFit);
            if (toStorage && keptPurchase_ != action->request) {
                keptPurchase_ = action->request;
                RM_LOGI("online shop: guest request %u has no room in the bag (%s): for its own storage", action->request, refused ? refused : "?");
            }
            if (!grid && !toStorage) {
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentPurchase(action->request, doesNotFit)) {
                    RM_LOGW("online shop: guest request %u not sent (%s%s%s); funds unchanged", action->request,
                            doesNotFit ? "item does not fit" : "inventory or offer unavailable", refused ? ": " : "", refused ? refused : "");
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            if (grid) {
                action->inventoryRevision = action->request;
                action->buyerGrid = *grid;
            }
        }
        if (const auto kept = action->kind == online_intermission::Kind::Take ? OwnEntryOf(*incoming, action->choice) : std::nullopt) {
            // Out of this player's own storage (2026-12-21): what fits of it goes to the bag, the rest stays.
            const char *why = nullptr, *refused = nullptr;
            const auto grid = inventory_.GuestKeptGrid(action->request, *kept, &why, &refused);
            if (!grid) {
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentTake(action->request, why)) {
                    RM_LOGW("online storage: guest request %u not sent (%s %s)", action->request, why, refused ? refused : "");
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            taking_ = kept;
            action->inventoryRevision = action->request;
            action->buyerGrid = *grid;
        } else if (action->kind == online_intermission::Kind::Take) {
            // M11b B5: an entry of the team box, planned against this grid as a purchase is (it must fit before the host
            // takes it out of the box).
            taking_.reset();
            const auto end = incoming->box.begin() + incoming->boxCount;
            const auto entry = std::find_if(incoming->box.begin(), end, [&](const auto& e) { return e.id == action->choice; });
            bool doesNotFit = false;
            const char* refused = nullptr;
            std::optional<online_inventory::Inventory> grid;
            if (entry != end) {
                online_intermission::Row row;
                row.gameItem = entry->item;
                row.quantity = entry->count;
                grid = inventory_.GuestPurchaseGrid(action->request, row, doesNotFit, &refused);
            }
            if (!grid) {
                const char* why = entry == end ? "Your partner took it first." : doesNotFit ? "There is no room for it in your inventory."
                                                                                            : "Your inventory could not be read. Try again.";
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentTake(action->request, why)) {
                    RM_LOGW("online box: guest request %u not sent (%s)", action->request, why);
                    if (entry != end && refused) {
                        // Which check said no, and the cells it was planned against (2026-12-09: "no room" with cells free).
                        std::string cells;
                        if (const auto own = inventory_.OwnGrid()) {
                            for (std::size_t i = 0; i < own->size(); ++i) {
                                char one[24];
                                std::snprintf(one, sizeof one, " C%u:%04Xx%u", static_cast<unsigned>(i), static_cast<unsigned>((*own)[i].item),
                                              static_cast<unsigned>((*own)[i].count));
                                cells += one;
                            }
                        } else cells = " (not read)";
                        RM_LOGW("online box: entry %u (%04X x%u) refused: %s; the grid:%s", static_cast<unsigned>(entry->id),
                                static_cast<unsigned>(entry->item), static_cast<unsigned>(entry->count), refused, cells.c_str());
                    }
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            action->inventoryRevision = action->request;
            action->buyerGrid = *grid;
        }
        if (action->kind == online_intermission::Kind::VoteStop || action->kind == online_intermission::Kind::PickStop) {
            // A stop's vote or pick (2026-12-09): sent with this grid (the base of what the stop delivers here); a choice
            // that hands an item over is voted only while this player holds one.
            const auto grid = inventory_.GuestGrid(action->request);
            const auto end = incoming->rows.begin() + incoming->count;
            const auto row = std::find_if(incoming->rows.begin(), end, [&](const auto& r) { return r.kind == action->kind && r.choice == action->choice; });
            const bool holds = action->kind != online_intermission::Kind::VoteStop || row == end || !row->gameItem ||
                               (grid && Holds(*grid, row->gameItem));
            if (!grid || !holds) {
                if (g_onlineStageUiHost.ViewModel().DeclineUnsentStop(action->request)) {
                    const std::string why = !grid ? "Your inventory could not be read. Try again." : "You do not hold what that choice hands over.";
                    RM_LOGW("online stop: my request %u not sent (%s)", action->request, why.c_str());
                    g->toasts.Push(why);
                    g_onlineStageUiHost.RequestRefresh();
                }
                return true;
            }
            action->inventoryRevision = action->request;
            action->buyerGrid = *grid;
            if (sentStop_ != action->request) {
                sentStop_ = action->request;
                RM_LOGI("online stop: my %s for choice %u \"%s\" sent", action->kind == online_intermission::Kind::VoteStop ? "vote" : "pick",
                        static_cast<unsigned>(action->choice) + 1, row == end ? "?" : row->title.c_str());
            }
        }
        // (once sent it is not withdrawn: the host may have paid for it or kept it already)
        if (TakesFromCell(action->kind) && sentCell_ != action->request) {
            if (!OwnCellStillThere(*action)) return true;
            sentCell_ = action->request;
        }
        nextSend_ = now + 1.0;
        if (action->kind == online_intermission::Kind::Take) sentTake_ = *action;
        netprobe::SendIntermissionAction(*action);
        return true;
    }

    static std::optional<online_intermission::OwnEntry> OwnEntryOf(const online_intermission::View& view, std::uint8_t id) {
        for (std::size_t i = 0; i < view.ownCount && i < view.own.size(); ++i)
            if (view.own[i].id == id) return view.own[i];
        return std::nullopt;
    }

    static bool Holds(const online_inventory::Inventory& grid, std::uint16_t item) {
        return std::any_of(grid.begin(), grid.end(), [&](const auto& c) { return c.item == item && c.count > 0; });
    }

    // ---- "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote") -----------------------

    // A seat's vote or pick: the host's session takes it (both votes in, the stop settles once).
    bool ApplyStop(int seat, const online_intermission::Action& action) {
        using namespace online_intermission;
        // The row still offered (the partner's vote changes the view's revision, not the choices).
        const auto& view = views_[seat];
        const bool offered = view.epoch == action.epoch && action.request > view.acknowledged && view.count <= view.rows.size() &&
            (view.phase == Phase::Stop || view.phase == Phase::Pick) &&
            std::any_of(view.rows.begin(), view.rows.begin() + view.count,
                        [&](const Row& row) { return row.enabled && row.kind == action.kind && row.choice == action.choice; });
        if (!offered) {
            Finish(seat, action.request, false, "That choice changed. Select it again.");
            return true;
        }
        const auto* run = session_->controller();
        const auto* stop = run ? run->CurrentStop() : nullptr;
        bool holds = false;
        std::string label;
        if (action.kind == Kind::VoteStop && stop && action.choice < stop->choices.size()) {
            const auto& c = stop->choices[action.choice];
            label = c.label;
            if (c.needs_item > 0 && c.needs_item <= UINT16_MAX) {
                holds = seat == 0 ? GridHolds(static_cast<std::uint32_t>(c.needs_item)) : Holds(action.buyerGrid, static_cast<std::uint16_t>(c.needs_item));
                if (!holds) {
                    Finish(seat, action.request, false, "You need " + c.needs_item_name + " for that choice.");
                    return true;
                }
            }
        }
        if (action.kind == Kind::PickStop)
            for (std::size_t i = 0; i < views_[seat].count; ++i)
                if (views_[seat].rows[i].kind == action.kind && views_[seat].rows[i].choice == action.choice) label = views_[seat].rows[i].title;
        // The guest's grid: the base of what the stop delivers to it (its own GuestGrid keeps the same one).
        if (seat != 0) {
            stopGrid_[seat] = action.buyerGrid;
            stopGridRevision_[seat] = action.inventoryRevision;
        }
        const auto revision = session_->NextCommandRevision(seat);
        if (!revision) return false;
        const auto settledBefore = session_->LastStop() ? session_->LastStop()->serial : 0u;
        const auto result = session_->ApplyCommand({seat, *revision, CommandFor(action.kind), action.choice, holds});
        if (!result.status.ok()) {
            RM_LOGW("online stop: seat=%d's %s %u refused: %s", seat, action.kind == Kind::VoteStop ? "vote" : "pick",
                    static_cast<unsigned>(action.choice) + 1, result.status.message.c_str());
            Finish(seat, action.request, false, result.status.message);
            return true;
        }
        Finish(seat, action.request, true, {});
        if (action.kind == Kind::PickStop) {
            RM_LOGI("online stop: seat=%d picks %u \"%s\" (its own)", seat, static_cast<unsigned>(action.choice) + 1, label.c_str());
            return true;
        }
        RM_LOGI("online stop: seat=%d votes choice %u \"%s\"%s", seat, static_cast<unsigned>(action.choice) + 1, label.c_str(),
                holds ? " (holds its item)" : "");
        const auto& last = session_->LastStop();
        if (last && last->serial != settledBefore) Settled(*last);
        return true;
    }

    // The stop settled on the host: said in the log, and each player's ammo for their own guns queued (from their grids).
    void Settled(const online_run::HostSession::StopRecord& s) {
        const auto* stop = session_->controller()->Stops().Find(s.id);
        const std::string title = stop ? stop->title : s.id;
        const std::string label = stop && s.choice >= 0 && static_cast<std::size_t>(s.choice) < stop->choices.size() ? stop->choices[s.choice].label : "?";
        const double chance = stop && s.choice >= 0 && static_cast<std::size_t>(s.choice) < stop->choices.size() ? stop->choices[s.choice].chance : 1.0;
        RM_LOGI("online stop: \"%s\" settled: %s, choice %d \"%s\" goes; %s", title.c_str(),
                online_intermission::VoteLine(s.votes, session_->Seats()).c_str(), s.choice + 1, label.c_str(),
                chance >= 0.999 ? "sure" : s.won ? "lucky" : "no luck");
        RM_LOGI("online stop: outcome \"%s\"; %s", s.result.c_str(), s.split.c_str());
        for (int seat = 0; seat < session_->Seats(); ++seat) {
            std::string gained;
            for (const auto& name : s.gained[static_cast<std::size_t>(seat)]) gained += (gained.empty() ? "" : ", ") + name;
            if (!gained.empty()) RM_LOGI("online stop: seat=%d gains %s", seat, gained.c_str());
            if (!s.ammo.empty()) QueueStopAmmo(seat, s.ammo);
            if (s.items[static_cast<std::size_t>(seat)])
                RM_LOGI("online stop: seat=%d gets %zu item(s), delivered one at a time", seat, s.items[static_cast<std::size_t>(seat)]);
        }
        if (s.takeItem > 0)
            RM_LOGI("online stop: seat=%d hands over %04X %s", s.giver, static_cast<unsigned>(s.takeItem),
                    GridItemName(static_cast<std::uint32_t>(s.takeItem)).c_str());
        dirty_ = true;
    }

    // Ammo for each gun the seat carries (or the one in its hands), a box each as solo's (the shop's bundle, else ten).
    void QueueStopAmmo(int seat, const std::string& kind) {
        const auto grid = seat == 0 ? inventory_.OwnGrid() : (stopGridRevision_[seat] ? std::optional{stopGrid_[seat]} : std::nullopt);
        if (!grid) {
            RM_LOGW("online stop: seat=%d's grid is unknown; no ammo from the stop", seat);
            return;
        }
        std::vector<std::uint32_t> ammo;
        for (const auto& cell : *grid) {
            if (!cell.item || (kind == "ammo_in_hand" && !cell.equipped)) continue;
            const std::uint32_t a = AmmoItemForGun(cell.item);
            if (a && std::find(ammo.begin(), ammo.end(), a) == ammo.end()) ammo.push_back(a);
        }
        for (const std::uint32_t a : ammo) {
            int bundle = 10;
            for (const rm::EquipmentDef& e : g->content->loadouts().equipment)
                if (e.game_item == static_cast<std::int64_t>(a) && e.bundle > 0) { bundle = e.bundle; break; }
            if (session_->QueueStopGrant(seat, rm::ItemGrant{static_cast<std::int64_t>(a), bundle, "stop"}))
                RM_LOGI("online stop: seat=%d gets %d of %04X %s (%s)", seat, bundle, a, GridItemName(a).c_str(), kind.c_str());
        }
        if (ammo.empty()) RM_LOGI("online stop: seat=%d: %s, but no gun of theirs takes ammo", seat, kind.c_str());
    }

    // The seat's next item from the stop on its way (planned against its grid: the host's own now, the guest's as its vote
    // or pick sent it). One that cannot even start goes to the team box or the Naira at once.
    bool StartStopDelivery(int seat) {
        const auto batch = session_->NextStopGrant(seat);
        if (!batch) return true;
        online_intermission::Action base{};
        base.epoch = epoch_;
        if (seat != 0) {
            base.inventoryRevision = stopGridRevision_[seat];
            base.buyerGrid = stopGrid_[seat];
        }
        const Purchase delivery{0, batch->revision, 0, false, true};
        if ((seat != 0 && !stopGridRevision_[seat]) || !inventory_.CanPurchase(seat, base, batch->items.front()) ||
            !inventory_.Begin(seat, base.inventoryRevision, *batch))
            return DropStop(seat, delivery, "it does not fit");
        purchases_[seat] = delivery;
        dirty_ = true;
        return true;
    }
    bool ServiceStopDelivery(int seat, const Purchase& delivery, online_stage::Delivery state) {
        if (state == online_stage::Delivery::Failed) {
            if (!inventory_.TakeDropped(seat)) return false;  // the exchange itself was lost
            return DropStop(seat, delivery, "its delivery was dropped");
        }
        if (state == online_stage::Delivery::Confirmed) {
            if (!session_->AcknowledgeGrants(seat, delivery.grant)) return false;
            RM_LOGI("online stop: seat=%d's item %u delivered", seat, delivery.grant);
            testproof::Prove("stop_items_each", true, Fmt("seat %d's item %u from the stop delivered (the host's log)", seat, delivery.grant));
            dirty_ = true;
        }
        return true;
    }
    bool DropStop(int seat, const Purchase& delivery, const char* why) {
        const auto went = session_->DropStopGrant(seat, delivery.grant);
        if (!went) return false;
        RM_LOGI("online stop: seat=%d's item %u not delivered (%s): to %s", seat, delivery.grant, why, went->c_str());
        if (seat == 0) g->toasts.Push("No room: to " + *went);
        dirty_ = true;
        return true;
    }

    // What the settled stop does on this machine, once (by its serial): this player's health back or lost, the item it
    // hands over; the run's arena numbers count the stop.
    void ApplyLocalStop(const online_intermission::View& view) {
        const auto& s = view.stop;
        // The choice as an online run has it (rm::OnlineVersion, 2026-12-20).
        const auto stop = g->content && s.index && s.index <= g->content->stops().stops.size()
                              ? std::optional{rm::OnlineVersion(g->content->stops().stops[s.index - 1u])} : std::nullopt;
        const auto* choice = stop && s.chosen && s.chosen <= stop->choices.size() ? &stop->choices[s.chosen - 1u] : nullptr;
        const bool won = (s.flags & online_intermission::kStopWon) != 0;
        const rm::StopOutcome* outcome = choice ? (won ? &choice->win : &choice->lose) : nullptr;
        const std::string fight = outcome ? outcome->next.fight : std::string();
        if (stop && stop->id == "merchant" && choice && choice->cost_naira > 0) voiceout::Say(rm::voices::Moment::Buy);  // his sale, on both PCs
        // A stop counts as its layer's arena, but a fight's stop is the next arena itself (core ChooseStop: no arena number of
        // its own).
        if (fight.empty()) {
            ++g_onlineStopArenas;
            RecordOnlineStopArena(run_, g->onlineWave.arenaNumber + g_onlineStopArenas);
        }
        // Wanderer, in this player's own profile (every achievement online, 2026-12-28), once its arena number (a fight's stop: the
        // fight's arena), so the same stop after CONTINUE does not count again.
        if (choice) CountOnlineStopTaken(run_, g->onlineWave.arenaNumber + g_onlineStopArenas + (fight.empty() ? 0 : 1));
        const auto player = engine::LocalPlayer();
        const auto hp = player ? engine::ReadHp(player) : std::nullopt;
        if (hp && hp->max > 0 && (s.hurt || s.heal)) {
            int left = hp->hp;
            if (s.heal) left = std::min(hp->max, left + static_cast<int>(std::lround(s.heal / 100.0 * hp->max)));
            // Never under the dying line: 1 written straight in is the game's "in death" (player_rescues.h HealthAfterOwnHurt);
            // one at or under it before the stop (bleeding out) is never put above their own by a heal the hurt then takes.
            if (s.hurt)
                left = std::max(std::min(hp->hp, re5::off::kPlayerDownAtHp), left - static_cast<int>(std::lround(s.hurt / 100.0 * hp->max)));
            if (left != hp->hp && engine::WriteHp(player, left))
                RM_LOGI("online stop: health %d -> %d (%s)", hp->hp, left, s.hurt ? "hurt" : "healed");
        }
        if (s.takeItem) {
            const int taken = TakeAmmo(s.takeItem, 1);
            RM_LOGI("online stop: %04X %s handed over (%d)", static_cast<unsigned>(s.takeItem), GridItemName(s.takeItem).c_str(), taken);
        }
        const char* who = session_ ? "host" : "guest";
        // The Quartermaster's Bet online (2026-12-22, card E; online_round_bet.h): its drops off on this PC from now on, for the
        // arena after the stop (its stage's own items are made as it loads, before the host's heartbeat says anything).
        if (outcome && (outcome->next.no_ammo_drops || outcome->next.no_herb_drops)) {
            g_onlineBetWatch.Arm(outcome->next.no_ammo_drops, outcome->next.no_herb_drops, epoch_);
            RM_LOGI("bet: online %s: no %s drops in the next arena, from now on (its own items too)", who,
                    outcome->next.no_herb_drops ? (outcome->next.no_ammo_drops ? "ammo or herb" : "herb") : "ammo");
        }
        // Wesker's Test online (2026-12-22, card E; online_weapons_rule.h): said here, kept in the next arena's heartbeat.
        if (outcome && !outcome->next.weapons.empty()) {
            RM_LOGI("rule: online %s: %s only in the next arena: the hands keep off the rest, the guns stay in the bag%s", who,
                    outcome->next.weapons.c_str(), outcome->next.flash_every > 0.0 ? ", flash grenades on their clock" : "");
        }
        RM_LOGI("online stop: %s settled on choice %u \"%s\" (%s; %s)", who, static_cast<unsigned>(s.chosen),
                choice ? choice->label.c_str() : "?", online_intermission::StopVoteLine(s, view.players).c_str(), won ? "won" : "lost");
        if (outcome) {
            if (g_onlineStopCredits.run != run_) g_onlineStopCredits = {run_};
            g_onlineStopCredits.arena = g->onlineWave.arenaNumber + 1 + g_onlineStopArenas;  // as SaveOnlineContinuation numbers it
            const std::int64_t prize = fight.empty() ? 0 : choice->fight_win.credits;
            g_onlineStopCredits.now += outcome->credits;
            g_onlineStopCredits.onClear += prize;
            if (outcome->credits > 0 || prize > 0)
                RM_LOGI("online stop: %s: %lld Credits now and %lld for its fight's clear, banked with the next arena", who,
                        static_cast<long long>(outcome->credits), static_cast<long long>(prize));
            // The next arena's part of it (2026-12-20, the other 8 stops online): what both PCs expect there.
            const auto& next = outcome->next;
            if (!fight.empty())
                RM_LOGI("online stop: %s: the \"%s\" fight (%s%s) is the next arena, for both PCs", who, stop->title.c_str(), fight.c_str(),
                        next.time_limit > 0.0 ? (", " + std::to_string(static_cast<int>(next.time_limit)) + " s").c_str() : "");
            if (next.contract == "melee")
                RM_LOGI("online stop: %s: the next arena's contract: %d melee kills between both players (the host counts them)", who,
                        next.contract_target);
            else if (next.contract == "no_hit")
                RM_LOGI("online stop: %s: the next arena's contract: no hit on either player (the host watches both)", who);
            if (next.easier) RM_LOGI("online stop: %s: the next arena is one tier easier", who);
            if (next.break_in_start) RM_LOGI("online stop: %s: a big one breaks in at the next arena's start (its map's own heavyweight)", who);
            // Online: the next batch (2026-12-28): the Executioner slipping away after you, Josh's drop at the next arena's start,
            // Irving's Loan for each player.
            if (!next.break_in_class.empty())
                RM_LOGI("online stop: %s: the %s breaks into the next arena (named, loaded with its stage on both PCs)", who, next.break_in_class.c_str());
            if (!next.supply_drop.empty())
                RM_LOGI("online stop: %s: a supply drop of %zu kind(s) for each player at the next arena's start", who, next.supply_drop.size());
            if (outcome->loan.Any())
                RM_LOGI("online stop: %s: %s lends each player %lld Naira now; each owes %lld in %d arena(s), any short and his men break "
                        "into %d arena(s) for both", who, outcome->loan.lender.c_str(), static_cast<long long>(outcome->naira),
                        static_cast<long long>(outcome->loan.due), outcome->loan.arenas, outcome->loan.break_ins);
            if (!outcome->items.empty()) RM_LOGI("online stop: %s: %zu kind(s) of item for each player", who, outcome->items.size());
        }
        if (choice) g->toasts.Push(online_intermission::StopVoteToast(s, view.players, choice->label));
    }

    // Irving's Loan online (2026-12-28, Online: the next batch, R): each player's own shop takes their share of it; once an
    // intermission on each PC, in the lines of its own stops.json (the choice's online version), the paid line when this player
    // paid theirs, the unpaid line when either player came up short (his men come for both). The loan logged as it changes.
    void SayOnlineLoan(const online_intermission::View& view) {
        const char* side = session_ ? "host" : "guest";
        if (view.loan != loanSeen_) {
            loanSeen_ = view.loan;
            if (view.loan.Any()) {
                const std::string line = g->content ? online_loan::Line(*g->content, view.loan) : std::string();
                RM_LOGI("online loan: %s: stop %u choice %u, this player owes %u Naira, %u arena(s) to go, %u arena(s) of collectors to come, "
                        "flags %u (1 each, 2 paid, 4 short): \"%s\"", side, static_cast<unsigned>(view.loan.stop), static_cast<unsigned>(view.loan.choice),
                        static_cast<unsigned>(view.loan.due), static_cast<unsigned>(view.loan.arenas), static_cast<unsigned>(view.loan.collectors),
                        static_cast<unsigned>(view.loan.flags), line.c_str());
            }
        }
        const auto loan = g->content ? online_loan::LoanOf(*g->content, view.loan) : std::nullopt;
        if (!loan) return;
        if ((view.loan.flags & online_intermission::kLoanPaid) && !(loanTold_ & 1)) {
            loanTold_ |= 1;
            if (!loan->paid.empty()) g->toasts.Push(Plain(loan->paid));
            RM_LOGI("online loan: %s: this player paid %s back at their shop: \"%s\"", side, loan->lender.c_str(), loan->paid.c_str());
        }
        if ((view.loan.flags & online_intermission::kLoanShort) && !(loanTold_ & 2)) {
            loanTold_ |= 2;
            if (!loan->unpaid.empty()) g->toasts.Push(Plain(loan->unpaid));
            RM_LOGI("online loan: %s: a player came up short: %s's men break into the next %u arena(s): \"%s\"", side, loan->lender.c_str(),
                    static_cast<unsigned>(view.loan.collectors), loan->unpaid.c_str());
        }
    }

    bool ShowOwnerView(const online_intermission::View& view) {
        auto& model = g_onlineStageUiHost.ViewModel();
        // Publish the owner's projected HP with the receipt that clears the pending request.
        // Stage the heal until the model accepts this revision. A replay must never add HP twice.
        const auto pending = model.PendingIntermissionAction();
        // Short on herbs uses the host's Ascension level on both PCs.
        const rm::AscensionMods asc =
            rm::ResolveAscension(g->content->economy().ascension, online_sessions::HostLobbyAscension());
        const double healFraction = asc.heal_fraction >= 0.0 ? asc.heal_fraction : g->content->economy().shop.heal_fraction;
        auto nextHeals = heals_;
        if (!nextHeals.Observe(view, pending, healFraction)) {
            RM_LOGW("online shop heal: %s: the heal's receipt did not check (request %u, its heal %.3f, this PC's %.3f, %s)",
                    session_ ? "host" : "guest", static_cast<unsigned>(view.acknowledged), view.healFraction, healFraction,
                    pending && pending->kind == online_intermission::Kind::BuyHeal ? "a heal asked" : "no heal asked");
            return false;
        }
        const bool bought = nextHeals.ShopHeals() > heals_.ShopHeals();
        const bool shop = view.phase == online_intermission::Phase::Shop;
        const auto owner = (shop || bought) ? engine::LocalPlayer() : 0;
        const auto hp = owner ? engine::ReadHp(owner) : std::nullopt;
        std::optional<online_intermission::ReviveHealth> revive;
        // Pair views have no recipient field. The fall mask and maximums use run seats, not native slots.
        const unsigned seat = view.players == 2 ? (session_ ? 0u : 1u) : view.recipient;
        if (shop && hp && seat < g_onlineMaxHealth.size()) {
            const bool fallen = (g->onlineWave.downSeats & (1u << seat)) != 0;
            const auto& cap = g_onlineMaxHealth[seat];
            revive = nextHeals.OnRevive(fallen, hp->hp, hp->max, g->content->economy().coop.revive_health,
                                        cap.Shared(g->matchGeneration) ? cap.baseMax : hp->max);
        }
        if (!model.ShowIntermission(epoch_, local_, view, revive)) return false;
        heals_ = nextHeals;
        if (bought) {
            RM_LOGI("online shop heal: %s: request %u counted (%.0f%% each, %u waiting, %d HP of kills): this player at %d/%d",
                    session_ ? "host" : "guest", static_cast<unsigned>(view.acknowledged), heals_.ShopFraction() * 100.0,
                    heals_.ShopHeals(), heals_.KillHp(), hp ? hp->hp : -1, hp ? hp->max : -1);
            if (revive) RM_LOGI("online shop heal: on revive %d/%d (+%d HP from shop heals)", revive->hp, revive->maximum, revive->shopGain);
        }
        // A refine bought or taken (2026-12-20, desk next-online-work): its REFINED card, once on this machine (a reward's comes
        // with the first view after it).
        if (const auto note = model.TakeRefineNote()) RM_LOGI("online refine: %s: %s", session_ ? "host" : "guest", note->c_str());
        if (const std::int64_t given = model.TakeGifts() * online_run::kGiveNaira; given > 0) {  // the partner's GIVE (own wallets)
            g->toasts.Push("Your partner gave you " + rm::NairaText(given));
            RM_LOGI("online shop: %s: the partner gave %lld Naira here", session_ ? "host" : "guest", static_cast<long long>(given));
        }
        SayOnlineLoan(view);
        if (view.phase == online_intermission::Phase::Shop && !shopTraitsTold_) {  // the shop's look, said once an intermission
            shopTraitsTold_ = true;
            int guns = 0, refines = 0, tinted = 0;
            for (std::size_t i = 0; i < view.count; ++i) {
                guns += view.rows[i].kind == online_intermission::Kind::Purchase && view.rows[i].gun.known;
                refines += view.rows[i].refined.known;
                tinted += view.rows[i].rarity > 1;
            }
            RM_LOGI("online shop: %s: %u rows, %d gun(s) with traits, %d refine(s) with traits, %d in a tier's colour, %u free restock(s), "
                    "%u gun tier(s), sales at %u%%", session_ ? "host" : "guest", static_cast<unsigned>(view.count), guns, refines, tinted,
                    static_cast<unsigned>(view.freeRestocks), static_cast<unsigned>(view.gunTierCount),
                    static_cast<unsigned>(view.salePercent ? view.salePercent : 50));
        }
        // The vote's whole run map (2026-12-21, the "Online: the same run as solo" workshop's V): said once a vote.
        if (view.phase == online_intermission::Phase::Route && lastPhase_ != online_intermission::Phase::Route) {
            int nodes = 0, tiers = 0, bosses = 0;
            for (const auto& layer : view.map.layers) {
                for (const auto& node : layer.nodes) {
                    ++nodes;
                    tiers += node.tier > 1;
                    bosses += g->content && !online_screens::BossName(*g->content, node.stage).empty();
                }
            }
            if (view.map.layers.empty()) {
                RM_LOGW("online map: %s: no run map in the vote's view (too big, or an older host): the road alone",
                        session_ ? "host" : "guest");
            } else {
                RM_LOGI("online map: %s: the whole run map, %zu layers and %d nodes (%d above tier 1, %d boss arenas), here at layer %u "
                        "(0: before the first), Ascension %u", session_ ? "host" : "guest", view.map.layers.size(), nodes, tiers, bosses,
                        view.map.here == online_screens::kNone ? 0u : static_cast<unsigned>(view.map.here) + 1u,
                        static_cast<unsigned>(view.map.ascension));
            }
        }
        // "?" stops (2026-12-09): met, said once; settled, done once on this machine.
        if (view.phase == online_intermission::Phase::Stop && lastPhase_ != online_intermission::Phase::Stop) {
            const auto* stop = g->content && view.stop.index <= g->content->stops().stops.size() ? &g->content->stops().stops[view.stop.index - 1u] : nullptr;
            RM_LOGI("online stop: %s meets \"%s\" (%u choices): each choice one vote for both, a split vote drawn", session_ ? "host" : "guest",
                    stop ? stop->title.c_str() : "?", static_cast<unsigned>(view.count));
            if (stop) {
                const rm::StopDef online = rm::OnlineVersion(*stop);
                for (std::size_t i = 0; i < online.choices.size(); ++i)
                    if (online.choices[i].label != stop->choices[i].label)
                        RM_LOGI("online stop: %s: choice %zu online reads \"%s\" (solo: \"%s\")", session_ ? "host" : "guest", i + 1,
                                online.choices[i].label.c_str(), stop->choices[i].label.c_str());
            }
        }
        // A gun's element to choose (an Epic refine's two, the Tricell Lab Bench's three, and a random one): said once a screen.
        const bool element = view.count && view.rows[0].kind == online_intermission::Kind::ChooseElement;
        if (element && !elementTold_) {
            std::string offered;
            for (std::size_t i = 0; i < view.count; ++i) {
                const int e = online_intermission::ElementOf(view.rows[i].quantity);
                if (view.rows[i].choice == online_intermission::kRandomElement || e < 0 || e >= static_cast<int>(rm::kAllElements.size()))
                    continue;
                offered += (offered.empty() ? "" : ", ") + std::string(rm::ElementName(static_cast<rm::Element>(e)));
            }
            RM_LOGI("online element: %s: choose %s's element: %u row(s), offered %s and a random one", session_ ? "host" : "guest",
                    view.rows[0].catalogId.empty() ? "a gun" : view.rows[0].catalogId.c_str(), static_cast<unsigned>(view.count),
                    offered.empty() ? "none" : offered.c_str());
        }
        elementTold_ = element;
        lastPhase_ = view.phase;
        TestGuideSawView(view, session_ != nullptr);
        if (view.stop.chosen && view.stop.serial != stopApplied_) {
            stopApplied_ = view.stop.serial;
            ApplyLocalStop(view);
        }
        // How the route vote went, once, on both screens (the couch vote's notice).
        if (view.phase == online_intermission::Phase::Chosen && !toldChosen_ && !view.status.empty()) {
            toldChosen_ = true;
            g->toasts.Push(view.status);
            // The loading card of the map change plays the draw (the host is P1, its guest P2).
            SetOnlineVoteDraw(view.voteStages, session_ ? 0 : 1, view.destination);
        }
        if (pending && TakesFromCell(pending->kind) && view.acknowledged == pending->request &&
            view.receipt == online_intermission::Receipt::Accepted) {
            TakeOutOfCell(pending->choice, pending->buyerGrid[pending->choice], pending->kind);
            g_onlineStageUiHost.RequestRefresh();
        }
        // The Merchant's word on this PC's own buy, upgrade or sale in the online SHOP (each PC its own player's).
        if (pending && view.acknowledged == pending->request && view.receipt == online_intermission::Receipt::Accepted) {
            switch (pending->kind) {
                case online_intermission::Kind::Purchase:
                case online_intermission::Kind::BuyHeal:
                case online_intermission::Kind::BuyRewardToken: voiceout::Say(rm::voices::Moment::Buy); break;
                case online_intermission::Kind::Upgrade: voiceout::Say(rm::voices::Moment::Refine); break;
                case online_intermission::Kind::Sell:
                case online_intermission::Kind::SellKept: voiceout::Say(rm::voices::Moment::Sell); break;
                default: break;
            }
        }
        if (pending && pending->kind == online_intermission::Kind::Take && view.acknowledged == pending->request &&
            view.receipt == online_intermission::Receipt::Accepted) {
            if (taking_ && taking_->id == pending->choice) {
                // Out of the own storage: a gun as it went in (its levels and rounds), before its newer SHOP steps.
                RM_LOGI("online storage: request %u: %04X taken out of the storage and delivered", pending->request, static_cast<unsigned>(taking_->item));
                if (online_intermission::GunItem(taking_->item)) RestoreOnlineKeptGun(run_, *taking_);
                g->toasts.Push("Taken from your storage");
            } else {
                RM_LOGI("online box: request %u taken out of the team box and delivered", pending->request);
                g->toasts.Push("Taken from the team box");
            }
            taking_.reset();
        }
        ToldNewInStorage(view, pending);
        return true;
    }

    // What came into this player's storage by itself (no room in the bag: a reward, a stop's or a chest's item, a purchase),
    // told once: on each PC for its own player, whatever the host did. A stored gun's note stays on the shop's ORGANIZE tile.
    void ToldNewInStorage(const online_intermission::View& view, const std::optional<online_intermission::Action>& pending) {
        if (view.phase != online_intermission::Phase::Shop) return;
        auto& seen = g_onlineKeptSeen;
        // A saved run going on brings its storage back: nothing of it is new.
        const bool back = seen.run != run_ && OnlineRunWentOn();
        if (seen.run != run_) seen = {run_, {}};
        const bool own = pending && pending->kind == online_intermission::Kind::Keep && view.acknowledged == pending->request &&
                         view.receipt == online_intermission::Receipt::Accepted;
        const std::uint32_t put = own ? MakeItemId(RecordItemId(pending->buyerGrid[pending->choice].item)) : 0u;
        std::vector<std::string> names;
        std::map<std::uint32_t, int> now;
        for (std::size_t i = 0; i < view.ownCount; ++i) {
            const auto& e = view.own[i];
            const int count = online_intermission::GunItem(e.item) ? 1 : e.count;
            now[e.item] = count;
            const auto before = seen.counts.find(e.item);
            const int more = count - (before == seen.counts.end() ? 0 : before->second);
            if (more <= 0 || e.item == put || back) continue;
            names.push_back(Plain(GridItemName(RecordItemId(e.item))) + (online_intermission::GunItem(e.item) ? std::string() : " x" + std::to_string(more)));
            RM_LOGI("online storage: %s: %04X x%d came into this player's storage", session_ ? "host" : "guest", static_cast<unsigned>(e.item), more);
        }
        seen.counts = std::move(now);
        if (names.empty()) return;
        g->toasts.Push("In your storage (ORGANIZE): " + names.front() +
                       (names.size() > 1 ? " and " + std::to_string(names.size() - 1) + " more" : std::string()));
    }

    // The actions that take an item out of one of the player's cells once accepted: a sale, the team box's Store, the storage's Keep.
    static bool TakesFromCell(online_intermission::Kind kind) {
        return kind == online_intermission::Kind::Sell || kind == online_intermission::Kind::Store || kind == online_intermission::Kind::Keep;
    }

    // A sale, a Store or a Keep is sent (or, the host's, applied) only while the cell still holds what the player chose, and
    // once the hands have let go of it (2026-12-21: a gun the hands kept stayed in the bag, sold or stored all the same);
    // otherwise it is withdrawn and the player told (M11b B5).
    bool OwnCellStillThere(const online_intermission::Action& action) {
        OnlineInventoryLocalView view;
        const auto player = engine::LocalPlayer();
        const bool same = action.choice < online_inventory::kCells && ReadOnlineInventoryLocal(player, view) &&
                          view.cells[action.choice].item == action.buyerGrid[action.choice].item &&
                          view.cells[action.choice].count == action.buyerGrid[action.choice].count;
        std::string why = "Your inventory changed. Select the item again.";
        bool free = false;
        if (same) {
            const auto grid = ReadGrid();
            std::string hands;
            free = action.choice < grid.size() && grid[action.choice].record && FreeHands(grid[action.choice].record, hands);
            if (!free) why = hands.empty() ? "Your hands could not let go of it. Try again." : hands + ".";
        }
        if (!free && g_onlineStageUiHost.ViewModel().DeclineUnsentSale(action.request, why)) {
            RM_LOGW("online shop: %s request %u withdrawn before it was sent (%s)",
                    action.kind == online_intermission::Kind::Store ? "team box" : action.kind == online_intermission::Kind::Keep ? "storage" : "sale",
                    action.request, why.c_str());
            g_onlineStageUiHost.RequestRefresh();
        }
        return free;
    }

    // The host paid for it, or keeps it in the team box or the player's storage: the item leaves the owner's grid (a gun or
    // grenade in the hands lets go first). Logged when the cell no longer holds it (the Naira stays paid; the box keeps its entry).
    static void TakeOutOfCell(std::uint8_t cell, const online_inventory::Cell& taken, online_intermission::Kind kind) {
        const bool box = kind == online_intermission::Kind::Store, kept = kind == online_intermission::Kind::Keep;
        const char* what = box ? "put in the team box" : kept ? "put in the storage" : "sold";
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
        g->toasts.Push((box ? "In the team box: " : kept ? "In your storage: " : "Sold ") + GridItemName(taken.item));
    }

    bool BuildViews(double now) {
        using namespace online_intermission;
        for (int seat = 0; seat < session_->Seats(); ++seat) {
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
            if (!SameShopStock(current, *next) && !SameRouteChoices(current, *next)) stockSince_[seat] = next->revision;
            if (seat == 0) {
                if (!ShowOwnerView(*next)) return false;
                g_onlineStageUiHost.RequestRefresh();
            }
            LogPairWallets(*next, seat, "host");
            current = std::move(*next);
            if (seat != 0) repeats_[seat].Changed();  // a change of the host's own view is nothing to send
        }
        dirty_ = false;
        return true;
    }

    bool Apply(int seat, const online_intermission::Action& action) {
        using namespace online_intermission;
        if (action.kind == Kind::ReadyForMap) {
            const auto& view = views_[seat];
            const auto arena = netprobe::GetArenaExchangeStatus();
            const bool replay = view.destination != loadedStage_ ||
                                (view.extras && online_new_enemies::NeedsLoad(*g->content, *view.extras, view.destination)) ||
                                (arena.hasSnapshot && !arena.snapshotStale && arena.snapshot.epoch == epoch_ && arena.snapshot.fallenSeats);
            const bool valid = seat != 0 && action.epoch == epoch_ && action.viewRevision == view.revision &&
                view.phase == Phase::Chosen && view.destination == online_maps::FromWire(action.choice) && replay &&
                online_maps::Supported(view.destination) && session_->ResolvedRouteVote().has_value();
            const bool accepted = valid && hostTravelArmed_;
            if (valid && !hostTravelArmed_) {
                static int told = 0;
                if (told++ < 6) RM_LOGI("online map: the guest is ready for %s; its receipt waits for the host's own capture", online_maps::Name(view.destination));
            }
            if (!accepted) {
                travelRequests_[seat] = 0;
                Finish(seat, action.request, false, {});
                return true;
            }
            travelRequests_[seat] = action.request;
            if (session_->Seats() == 2) ReleaseTravelReceipts();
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
        if (action.kind == Kind::Keep) {
            // K1 "own" (2026-12-21): kept for this player alone, a gun with its rounds and levels; the owner takes the item out of
            // its grid once this is accepted.
            if (!AllowsKeep(views_[seat], action)) {
                Finish(seat, action.request, false, "That item cannot go in your storage.");
                return true;
            }
            const auto& cell = action.buyerGrid[action.choice];
            const std::uint32_t item = MakeItemId(RecordItemId(cell.item));
            if (!CanComeBack(item)) {
                Finish(seat, action.request, false, "That item cannot go in your storage.");
                return true;
            }
            const auto id = session_->Keep(seat, item, cell.count, cell.levels0, cell.levels1);
            if (!id) {
                Finish(seat, action.request, false, session_->KeepsGun(seat, item) ? "Your storage has one of these already." : "Your storage is full.");
                return true;
            }
            RM_LOGI("online storage: seat=%d put %04X x%u (cell %u, levels %08X %08X) in its storage, entry %u", seat, cell.item, cell.count,
                    static_cast<unsigned>(action.choice) + 1, cell.levels0, cell.levels1, static_cast<unsigned>(*id));
            Finish(seat, action.request, true, {});
            return true;
        }
        if (action.kind == Kind::SellKept) {
            const auto entry = AllowsSellKept(views_[seat], action) ? session_->KeptEntry(seat, action.choice) : std::nullopt;
            const auto paid = entry ? session_->SellKept(seat, action.choice) : std::nullopt;
            if (!paid) {
                Finish(seat, action.request, false, "That item cannot be sold.");
                return true;
            }
            RM_LOGI("online storage: seat=%d sold %04X x%d out of its storage for %lld Naira", seat, static_cast<unsigned>(entry->item), entry->count,
                    static_cast<long long>(*paid));
            Finish(seat, action.request, true, {});
            return true;
        }
        if (action.kind == Kind::Take && AllowsTake(views_[seat], action) && session_->KeptEntry(seat, action.choice)) {
            // Out of the taker's own storage: what fits goes to the bag as a purchase does, and leaves the storage once it is there.
            const auto entry = *session_->KeptEntry(seat, action.choice);
            const bool gun = GunItem(static_cast<std::uint16_t>(entry.item));
            const char *told = nullptr, *why = nullptr;
            const int fits = inventory_.KeptFits(seat, action, entry.item, gun ? 1 : entry.count, &told, &why);
            if (fits <= 0 || !inventory_.CanPurchase(seat, action, rm::ItemGrant{entry.item, fits, "own_storage"}, &why)) {
                RM_LOGW("online storage: seat=%d's take of %04X refused: %s", seat, static_cast<unsigned>(entry.item), why ? why : "?");
                Finish(seat, action.request, false, told);
                return true;
            }
            const auto batch = session_->TakeKept(seat, action.choice, fits);
            if (!batch) {
                Finish(seat, action.request, false, "Wait for your last choice to finish, then take it.");
                return true;
            }
            if (seat == 0) taking_ = OwnEntryOf(views_[0], action.choice);
            RM_LOGI("online storage: seat=%d takes entry %u (%04X, %d of %d) out of its storage", seat, static_cast<unsigned>(action.choice),
                    static_cast<unsigned>(entry.item), fits, gun ? 1 : entry.count);
            Purchase taken{action.request, batch->revision};
            taken.kept = true;
            if (!inventory_.Begin(seat, action.inventoryRevision, *batch)) return StaysKept(seat, taken);
            purchases_[seat] = taken;
            return true;
        }
        if (action.kind == Kind::Take) {
            // The entry goes to the taker as a purchase does (it must fit first); a delivery that fails puts it back.
            if (seat == 0) taking_.reset();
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
            Purchase taken{action.request, batch->revision, 0, true};
            for (int i = 0; i < static_cast<int>(views_[seat].box.size()); ++i)
                if (views_[seat].box[i].id == action.choice) { taken.oldSlot = i; break; }
            if (!inventory_.Begin(seat, action.inventoryRevision, *batch)) return ReturnToBox(seat, taken);
            purchases_[seat] = taken;
            dirty_ = true;  // the box changed for both players
            return true;
        }
        if (action.kind == Kind::VoteStop || action.kind == Kind::PickStop) return ApplyStop(seat, action);
        if (!AllowsAction(views_[seat], action, stockSince_[seat])) {
            Finish(seat, action.request, false, "That choice changed. Select it again.");
            return true;
        }
        bool toStorage = false;
        if (action.kind == Kind::Purchase) {
            const auto grant = session_->PreviewShopItem(seat, action.choice);
            const char* why = nullptr;
            const bool fits = grant && (seat == 0 || action.inventoryRevision) && inventory_.CanPurchase(seat, action, *grant, &why);
            if (grant && !fits && seat == 0 && OnlineIntermissionInventory::Unread(why)) {
                RM_LOGW("online shop: the host's purchase of %04X waits for another try (%s)", static_cast<unsigned>(grant->game_item), why ? why : "?");
                Finish(seat, action.request, false, "Your inventory could not be read. Try again.");
                return true;
            }
            // No room in the bag: into the buyer's own storage, as solo (2026-12-21, K1 "own").
            toStorage = grant && !fits && CanComeBack(grant->game_item) && session_->RoomToKeep(seat, grant->game_item, KeptCount(*grant));
            if (!fits && !toStorage) {
                Finish(seat, action.request, false, "There is no room for it in your inventory or your storage.");
                return true;
            }
        }
        const auto revision = session_->NextCommandRevision(seat);
        if (!revision) return false;
        const auto waiting = action.kind == Kind::ChooseElement ? session_->PendingElementChoice(seat) : std::nullopt;
        std::string chosenTitle;
        for (std::size_t i = 0; i < views_[seat].count; ++i)
            if (views_[seat].rows[i].kind == action.kind && views_[seat].rows[i].choice == action.choice) chosenTitle = views_[seat].rows[i].title;
        const std::int64_t balanceBefore = session_->SeatSupplies(seat);  // the buyer's own
        const std::string fork = action.kind == Kind::VoteRoute ? Fork() : std::string();
        std::array<int,4> ballots{-1,-1,-1,-1};
        if (!fork.empty()) {
            for (int i=0;i<session_->Seats();++i) ballots[i] = session_->RouteVoteForSeat(i).value_or(-1);
            ballots[seat] = action.choice;
        }
        const auto result = session_->ApplyCommand({seat, *revision, CommandFor(action.kind), action.choice});
        if (!result.status.ok()) {
            Finish(seat, action.request, false, result.status.message);
            return true;
        }
        if (!fork.empty()) KeepVotes(fork,ballots);
        if (action.kind == Kind::Purchase) {
            const auto batch = session_->PendingGrantsForSeat(seat);
            if (!batch) return false;
            const std::int64_t price = std::max<std::int64_t>(0, balanceBefore - session_->SeatSupplies(seat));
            const Purchase bought{action.request, batch->revision, price};
            if (toStorage) {
                if (!session_->KeepShopGrants(seat, batch->revision)) return Refund(seat, bought);
                RM_LOGI("online storage: seat=%d bought %04X x%d with no room in the bag: in its storage", seat,
                        static_cast<unsigned>(batch->items.front().game_item), batch->items.front().count);
                Finish(seat, action.request, true, {});
                return true;
            }
            if (!inventory_.Begin(seat, action.inventoryRevision, *batch)) return Refund(seat, bought);  // M11b A2
            purchases_[seat] = bought;
            dirty_ = true; // publish the debit even while the buyer confirms delivery
        } else {
            Finish(seat, action.request, true, {}, result.healFraction);
            // Heals, reroll tokens and RESTOCK too (Discord "+50%/+30% Health Pickup on Shop Doesn't Always Work", 2026-12-29:
            // a heal bought online left no line on either PC).
            if (action.kind == Kind::Upgrade || action.kind == Kind::BuyHeal || action.kind == Kind::BuyRewardToken ||
                action.kind == Kind::Reroll) {
                const std::string heal = action.kind == Kind::BuyHeal
                    ? " (request " + std::to_string(action.request) + ", heals its owner " +
                          std::to_string(std::lround(result.healFraction * 100.0)) + "% of their health)"
                    : std::string{};
                RM_LOGI("online shop: seat=%d bought \"%s\" for %lld Naira%s", seat,
                        !chosenTitle.empty() ? chosenTitle.c_str() : action.kind == Kind::Reroll ? "RESTOCK" : "?",
                        static_cast<long long>(balanceBefore - session_->SeatSupplies(seat)), heal.c_str());
            }
            if (action.kind == Kind::ReturnToShop) {
                RM_LOGI("online shop: seat=%d back in its shop from the run map (B), phase %s, route votes %s", seat,
                        std::string(rm::PhaseName(session_->phase())).c_str(), online_intermission::RouteVoteLine(*session_).c_str());
            }
            if (action.kind == Kind::Give) {
                const int to = session_->GiveTarget(seat, action.choice);
                RM_LOGI("online shop: seat=%d gave seat %d %lld Naira (now %lld and %lld)", seat, to, static_cast<long long>(online_run::kGiveNaira),
                        static_cast<long long>(session_->SeatSupplies(seat)), static_cast<long long>(session_->SeatSupplies(to)));
            }
            if (action.kind == Kind::ChooseElement && waiting) {
                const auto gun = session_->SeatWeapon(seat, waiting->instance_id);
                const auto element = gun && !gun->elements.empty() ? std::optional{gun->elements.front()} : std::nullopt;
                const auto* def = element ? g->content->FindElement(*element, waiting->evolved) : nullptr;
                RM_LOGI("online element: seat=%d's %s gets %s (%s of %zu offered%s)", seat, waiting->base_id.c_str(),
                        element ? std::string(rm::ElementName(*element)).c_str() : "none",
                        action.choice == kRandomElement ? "random" : ("choice " + std::to_string(action.choice + 1)).c_str(),
                        waiting->offer.size(), waiting->evolved ? ", evolved" : "");
                if (seat == 0 && def) g->toasts.Push(def->name + (action.choice == kRandomElement ? " (random)" : ""));
            }
            if (action.kind == Kind::VoteRoute && session_->phase() == rm::Phase::Stop) {
                // The route vote went to a "?" stop (2026-12-09): no travel; the stop's vote opens on both screens.
                RM_LOGI("online stop: the route vote went to a \"?\" stop (%s)",
                        online_intermission::VoteLine(session_->StopRouteVotes(), session_->Seats()).c_str());
            }
            if (action.kind == Kind::VoteRoute && session_->ResolvedRouteVote()) {
                RM_LOGI("online intermission: route votes resolved, stage=%d (%s, choice %d goes)",
                        session_->controller()->PlannedMapKey(), online_intermission::RouteVoteLine(*session_).c_str(),
                        *session_->ResolvedRouteVote() + 1);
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

    // A take from the own storage whose delivery could not start or finish: it never left it.
    bool StaysKept(int seat, const Purchase& taken) {
        if (!session_->DropKeptTake(seat, taken.grant)) return false;
        RM_LOGI("online storage: seat=%d request=%u not delivered; still in its storage", seat, taken.request);
        Finish(seat, taken.request, false, "It could not be delivered. It is still in your storage.");
        return true;
    }
    // What could not be made again would never come out of the storage.
    static bool CanComeBack(std::int64_t item) {
        const auto make = MakeItemId(static_cast<std::uint32_t>(item));
        return start_items::DeliveredRecord(item) != 0 && OnlineDeliverableRecord(ItemRecord(make), make);
    }
    static int KeptCount(const rm::ItemGrant& grant) {
        return online_intermission::GunItem(static_cast<std::uint16_t>(grant.game_item)) ? 1 : grant.count;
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
    std::array<online_intermission::View, 4> views_{};
    std::array<std::uint32_t, 4> stockSince_{};
    std::array<Receipt, 4> receipts_{};
    std::array<std::optional<Purchase>, 4> purchases_{};
    std::array<bool, 4> ready_{};
    std::uint32_t guestView_ = 0;
    double nextSend_ = 0.0;     // the guest's action
    std::array<online_wire::Repeat, 4> repeats_{};
    bool armed_ = false;
    bool dirty_ = true;
    bool restocked_ = false;  // RestockAtClear's one look
    std::vector<std::uint16_t> restockedGuns_;  // ... each gun done (its bag busy: tried again the next tick)
    std::array<std::uint32_t, 4> travelRequests_{};
    bool hostTravelArmed_ = false;
    bool toldChosen_ = false;
    std::uint32_t mapRequest_ = 0;
    double nextMapSend_ = 0;
    // "?" stops (2026-12-09): the guest's grid as its last vote or pick sent it, the stop done here, the last phase shown.
    std::array<online_inventory::Inventory, 4> stopGrid_{};
    std::array<std::uint32_t, 4> stopGridRevision_{};
    std::uint16_t stopApplied_ = 0;
    bool shopTraitsTold_ = false;
    bool elementTold_ = false;  // the element screen said (online element: ...)
    std::uint8_t loanTold_ = 0;                  // SayOnlineLoan's lines said in this intermission: 1 paid, 2 unpaid
    online_intermission::LoanBlock loanSeen_{};  // ... and the loan as last logged
    std::optional<online_intermission::OwnEntry> taking_;  // this PC's player's entry on its way out of its own storage
    std::uint32_t keptPurchase_ = 0;                       // the guest's last purchase sent for its storage
    std::optional<online_intermission::Action> sentTake_;
    std::uint32_t sentCell_ = 0;                           // the guest's last sale, Store or Keep sent
    std::uint32_t sentStop_ = 0;
    online_intermission::Phase lastPhase_ = online_intermission::Phase::Shop;
};
