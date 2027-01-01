// Game-thread owner-only delivery for item purchases after a cleared arena.
// Include after online_stage_reward_grid_callbacks.inc. The intermission owns
// this object on both peers until the shop ends; the older reward-grid service
// must no longer consume inventory snapshots or commands at that point.
class OnlineIntermissionInventory {
public:
    OnlineIntermissionInventory(std::uint64_t epoch, int generation, std::uint8_t local,
                                std::uint8_t peer, bool host)
        : ctx_{epoch, generation, local, peer, host} {}

    bool ServiceOrganizer(double now) {
        auto& ui = g_onlineStageUiHost.ViewModel();
        std::optional<online_stage_ui::GridMove> move;
        if (!ui.ReadOrganizerRequest(move) || (!move && now < nextGridRead_)) return true;
        nextGridRead_ = now + 0.25;
        // The own storage's prices (2026-12-21, K1 "own"), as the bag's cells': the host's SellKept pays the same.
        if (const auto kept = ui.OwnStorage(); !kept.empty()) {
            std::map<std::uint8_t, std::int64_t> prices;
            const double share = ui.SaleShare();
            for (const auto& e : kept) {
                const auto tier = online_intermission::GunItem(e.item) ? ui.GunTier(e.item) : std::nullopt;
                prices[e.id] = e.item == 0x013E && OnlineLocalSkin() == "jill_fairytale" ? 0 : rm::ItemSaleValue(*g->content, e.item, e.count, tier.value_or(rm::Rarity::Common), share);
            }
            if (ui.PriceOwnStorage(prices)) g_onlineStageUiHost.RequestRefresh();
        }
        // The team box's and the storage's items by name and icon (M11b B5), as the grid's are named here.
        if (const auto items = ui.TeamBoxItems(); !items.empty()) {
            std::map<std::uint16_t, std::pair<std::string, std::string>> names;
            for (const auto item : items) {
                const std::uint32_t record = RecordItemId(item);  // a stored launcher by its own name, as the bag's
                names[item] = {Plain(GridItemName(record)), GridItemIcon(record)};
            }
            if (ui.NameTeamBox(names)) g_onlineStageUiHost.RequestRefresh();
        }
        const auto player = engine::LocalPlayer();
        OnlineInventoryLocalView view;
        if (!Guard(this, ctx_.epoch, 3, ctx_.generation, player) || !ReadOnlineInventoryLocal(player, view)) {
            if (move) { ui.CancelOrganizerMove(); g_onlineStageUiHost.RequestRefresh(); }
            return true;
        }
        bool changed = false;
        // Rounds on the gun that takes them (or the gun on its rounds) load it, herbs mix and stacks go together, as RE5's
        // organize does (CombineCells, no run storage online: M11b B5).
        if (move && move->before == view.cells) {
            std::string why;
            if (!Guard(this, ctx_.epoch, 3, ctx_.generation, player)) return Fail("inventory owner changed");
            if (const int loaded = CombineCells(move->from, move->to, why, false); loaded != 0) {
                if (loaded < 0 && !why.empty()) g->toasts.Push(why);
                if (!ReadOnlineInventoryLocal(player, view) || !Guard(this, ctx_.epoch, 3, ctx_.generation, player))
                    return Fail("inventory load could not be read back");
                move.reset();
                changed = loaded < 0;
                if (ui.UpdateOrganizer(view.cells, OrganizerLabels(view), true, changed, OrganizerIcons(view), OrganizerInfo(view, ui)))
                    g_onlineStageUiHost.RequestRefresh();
                return true;
            }
        }
        if (move) {
            changed = move->before != view.cells;
            if (!changed) {
                const auto source = view.records[move->from], destination = view.records[move->to];
                auto target = view.cells;
                std::swap(target[move->from], target[move->to]);
                const auto hand = ReadOr<int>(player + re5::off::kPlayerWeaponCell, -1);
                if (!source || !Guard(this, ctx_.epoch, 3, ctx_.generation, player)) return Fail("inventory owner changed");
                const bool moved = SwapGridCells(move->from, move->to, source, destination);
                if (!ReadOnlineInventoryLocal(player, view) || !Guard(this, ctx_.epoch, 3, ctx_.generation, player))
                    return Fail("inventory move could not be read back");
                if (!moved && view.cells == move->before) changed = true;
                else if (view.cells != target || view.records[move->from] != destination || view.records[move->to] != source)
                    return Fail("inventory slots did not match after the move");
                else if (hand >= 0 && hand < kGridCells &&
                         (target[move->from].equipped || target[move->to].equipped) &&
                         ReadOr<int>(player + re5::off::kPlayerWeaponCell, -1) !=
                             (target[move->from].equipped ? move->from : move->to))
                    return Fail("equipped inventory slot did not match after the move");
            }
        }
        if (ui.UpdateOrganizer(view.cells, OrganizerLabels(view), move.has_value(), changed, OrganizerIcons(view), OrganizerInfo(view, ui)))
            g_onlineStageUiHost.RequestRefresh();
        return true;
    }

    static std::array<std::string, online_inventory::kCells> OrganizerLabels(const OnlineInventoryLocalView& view) {
        std::array<std::string, online_inventory::kCells> labels{};
        for (std::size_t i = 0; i < view.cells.size(); ++i)
            if (view.cells[i].item) labels[i] = Plain(GridItemName(view.cells[i].item));
        return labels;
    }
    static std::array<std::string, online_inventory::kCells> OrganizerIcons(const OnlineInventoryLocalView& view) {
        std::array<std::string, online_inventory::kCells> icons{};
        for (std::size_t i = 0; i < view.cells.size(); ++i)
            if (view.cells[i].item) icons[i] = GridItemIcon(view.cells[i].item);
        return icons;
    }
    // Each cell's gun's rounds (the "load" hint), what it sells for (M11b B5: the content's value; since 2026-12-20 a gun at the
    // tier the shop's view gives it and every item at the seat's share, as the host's Sell pays; a gun the view does not name at
    // Common, "+"), and which cells it combines with (a herb mix, a stack with room, rounds and their gun).
    static online_stage_ui::OrganizerCellInfo OrganizerInfo(const OnlineInventoryLocalView& view, const online_stage_ui::Model& ui) {
        online_stage_ui::OrganizerCellInfo info;
        const double share = ui.SaleShare();
        for (std::size_t i = 0; i < view.cells.size(); ++i) {
            const auto& a = view.cells[i];
            if (!a.item) continue;
            info.ammo[i] = static_cast<std::uint16_t>(AmmoItemForGun(a.item));
            const bool gun = IsWeaponItem(a.item) && !IsKnifeItem(a.item);
            if (a.item != re5::addr::kItemKnife && a.item != re5::addr::kItemUnarmed) {
                const std::optional<rm::Rarity> tier = gun ? ui.GunTier(a.item) : std::nullopt;
                info.prices[i] = a.item == 0x013E && OnlineLocalSkin() == "jill_fairytale" ? 0 : rm::ItemSaleValue(*g->content, MakeItemId(RecordItemId(a.item)), a.count, tier.value_or(rm::Rarity::Common), share);
                info.atLeast[i] = gun && !tier && info.prices[i] > 0;
            }
            for (std::size_t j = 0; j < view.cells.size(); ++j) {
                const auto& b = view.cells[j];
                if (j == i || !b.item) continue;
                const bool mix = CombineResult(a.item, b.item) != 0;
                const bool load = (IsAmmoItem(a.item) && AmmoItemForGun(b.item) == a.item) ||
                                  (IsAmmoItem(b.item) && AmmoItemForGun(a.item) == b.item);
                const int max = ItemStackMax(a.item);
                const bool stack = a.item == b.item && max > 1 && !IsWeaponItem(a.item) && b.count < max;
                if (mix || load || stack) info.combos[i] = static_cast<std::uint16_t>(info.combos[i] | (1u << j));
            }
        }
        return info;
    }

    // After the guest reward settles, this service delivers shop commands to
    // the owner and keeps retrying any unacknowledged delivery.
    bool Tick(double now, bool guestShopping) {
        if (failed_ || !std::isfinite(now) || !Live()) return Fail("inventory session changed");
        if (ctx_.host && !guestShopping) return true; // guest's reward still owns the network inventory stream
        const auto status = netprobe::GetInventoryExchangeStatus();
        // M11b A2 (2026-11-30): a refused command answers that command only (the reward's, paid as Naira, or a purchase,
        // refunded): the exchange goes on, its next revision after the last answered one.
        if (!status.armed || status.localIsHost != ctx_.host || status.epoch != ctx_.epoch ||
            status.snapshotRejected) return Fail("inventory exchange was rejected");
        const auto command = !ctx_.host ? netprobe::PendingInventoryCommand() : std::nullopt;
        if (command) {
            if (!ownGrid_ || !ownRequest_ || command->revision < 3 || command->revision != status.settled + 1)
                return RejectCommand(command->revision, "shop command has no corresponding owner purchase");
            if (!guestCommandStarted_) guestCommandStarted_ = GetTickCount64();
            const auto applied = ApplyGuest(*ownGrid_, command->inventory, command->revision);
            if (applied == online_stage::RewardOwnerApply::Pending && GetTickCount64() - guestCommandStarted_ < 10000)
                return true;
            const bool accepted = applied == online_stage::RewardOwnerApply::Applied;
            if (!netprobe::ResolveInventoryCommand(command->revision, accepted))
                return Fail("shop inventory response could not be recorded");
            netprobe::SendInventoryAcknowledgement();
            if (applied == online_stage::RewardOwnerApply::Partial) return Fail("shop inventory was written in part");
            // M11b A2: refused with nothing written: the host refunds the purchase and the shop goes on.
            if (!accepted) RM_LOGW("online shop: revision %u refused with nothing written; the host refunds it", command->revision);
            guestCommandStarted_ = 0;
        }
        const int link = netprobe::CurrentPeer();
        if (now >= nextSend_[link]) {
            nextSend_[link] = now + 1.0;
            if (ctx_.host) {
                // The last reward snapshot ACK can be lost across the service
                // transition; continue advertising the receiver's last ACK.
                netprobe::SendInventorySnapshotAcknowledgement();
                if (deliveries_[link + 1]) netprobe::SendInventoryCommand();
            } else {
                if (status.settled >= 2) netprobe::SendInventoryAcknowledgement();  // the last answer, either way
            }
        }
        return true;
    }

    // Carry the snapshot in the request itself. Retries must use the exact same base,
    // even after the owner's native inventory has already accepted the purchase.
    std::optional<online_inventory::Inventory> GuestPurchaseGrid(std::uint32_t request,
                                                                const online_intermission::Row& row,
                                                                bool& doesNotFit, const char** why = nullptr) {
        if (failed_ || ctx_.host || !request || request < ownRequest_) return std::nullopt;
        if (request == ownRequest_) return ownGrid_;
        const auto grid = ReadOwn();
        if (!grid) return std::nullopt;
        // Only the owner knows about hidden records and the game's stack limit.
        // Check those before the host can debit the shared wallet.
        const char* no = nullptr;
        if (!MakeTarget(true, *grid, rm::ItemGrant{row.gameItem, row.quantity, "shop"}, &no)) {
            if (why) *why = no;
            doesNotFit = !Unread(no);
            if (doesNotFit) LogNoPlace("shop", request, row.gameItem, row.quantity, *grid, no);
            return std::nullopt;
        }
        ownRequest_ = request;
        ownGrid_ = grid;
        return grid;
    }

    // A refusal of MakeTarget or Fits that is no lack of room: the bag was not read, or changed as it was. Another try may do.
    static bool Unread(const char* why) { return !why || why == kUnread || why == kChanged; }
    // The cells a guest's "no room" was planned against, once a request (2026-12-22, MrPatriot: "That stack is full." and a
    // second herb sent to storage, three cells free, and the log said only which check refused).
    void LogNoPlace(const char* what, std::uint32_t request, std::int64_t item, int count, const online_inventory::Inventory& grid,
                    const char* why) {
        if (request == noPlaceLogged_) return;
        noPlaceLogged_ = request;
        std::string cells;
        for (std::size_t i = 0; i < grid.size(); ++i) {
            char one[24];
            std::snprintf(one, sizeof one, " C%u:%04Xx%u", static_cast<unsigned>(i + 1), static_cast<unsigned>(grid[i].item),
                          static_cast<unsigned>(grid[i].count));
            cells += one;
        }
        RM_LOGI("online %s: guest request %u, %04X x%d has no place (%s); the grid (cells from 1):%s", what, request,
                static_cast<unsigned>(item), count, why ? why : "?", cells.c_str());
    }
    // Why this item has no place in this grid, as the storage's take says it (solo's words).
    static const char* NoPlaceText(const online_inventory::Inventory& grid, std::int64_t item) {
        const std::uint32_t id = start_items::DeliveredRecord(item);
        for (const auto& cell : grid)
            if (cell.item && cell.item == id)
                return online_intermission::GunItem(static_cast<std::uint16_t>(item)) ? "You have one already." : "That stack is full.";
        return "There is no room for it in your inventory.";
    }

    // How many of a storage entry's item (a gun: 1) this grid takes now, as a delivery would place them (2026-12-21, the own
    // storage: matching stacks fill first and the rest stays stored, as solo). 0: none, `why` says which check.
    int Fits(bool localOwner, const online_inventory::Inventory& grid, std::int64_t item, int count, const char** why = nullptr) {
        if (why) *why = "its count or record is none a bag takes";
        if (count <= 0) return 0;
        const bool gun = online_intermission::GunItem(static_cast<std::uint16_t>(item));
        const std::uint32_t id = start_items::DeliveredRecord(item);
        if (!id) return 0;
        const OnlineGuestStacks stacks(!localOwner);
        OnlineInventoryLocalView view;
        if (localOwner) {
            const bool read = ReadOnlineInventoryLocal(engine::LocalPlayer(), view);
            if (!read || view.cells != grid) {
                if (why) *why = read ? kChanged : kUnread;
                return 0;
            }
        } else view = ProvisionalOnlineGuestView(grid);
        OnlineStartingGridRules rules{&view, 0, 0};
        const auto plan = online_stage::PlanRewardGrid(grid, {{static_cast<std::int64_t>(id), gun ? 1 : count, "own_storage"}}, OnlineStartingItemCapacity, &rules,
                                                      localOwner ? CanCreateOnlineRewardItem : nullptr, OnlineNewRecordCapacity);
        const int fits = plan ? (gun ? 1 : count) - plan->overflowCounts.front() : 0;
        if (fits <= 0) {
            if (why) *why = "no free cell or stack takes any of it";
            return 0;
        }
        // (the whole of a delivery's checks, for the amount that goes)
        return MakeTarget(localOwner, grid, rm::ItemGrant{item, fits, "own_storage"}, why) ? fits : 0;
    }
    // The guest's Take out of its own storage: the grid it is sent with, when some of the entry fits.
    std::optional<online_inventory::Inventory> GuestKeptGrid(std::uint32_t request, const online_intermission::OwnEntry& entry,
                                                             const char** told, const char** why) {
        *told = "Your inventory could not be read. Try again.";
        if (failed_ || ctx_.host || !request || request < ownRequest_) return std::nullopt;
        if (request == ownRequest_) return ownGrid_;
        const auto grid = ReadOwn();
        if (!grid) return std::nullopt;
        if (!Fits(true, *grid, entry.item, std::max<int>(1, entry.count), why)) {
            if (!Unread(*why)) {
                *told = NoPlaceText(*grid, entry.item);
                LogNoPlace("storage", request, entry.item, std::max<int>(1, entry.count), *grid, *why);
            }
            return std::nullopt;
        }
        ownRequest_ = request;
        ownGrid_ = grid;
        return grid;
    }
    // The host's: how many go to the seat's bag (0: none, or the bag cannot be read; `told` for the player, `why` for the log).
    int KeptFits(int seat, const online_intermission::Action& action, std::int64_t item, int count, const char** told, const char** why) {
        *told = "Your inventory could not be read. Try again.";
        *why = kUnread;
        if (failed_ || !ctx_.host || !Live() || seat < 0 || seat >= netprobe::GroupSize() || deliveries_[seat] ||
            (seat != 0 && (!action.inventoryRevision || !online_inventory::ValidateInventoryShape(action.buyerGrid)))) return 0;
        const auto grid = seat == 0 ? ReadOwn() : std::optional{action.buyerGrid};
        const int fits = grid ? Fits(seat == 0, *grid, item, count, why) : 0;
        if (grid && fits <= 0 && !Unread(*why)) *told = NoPlaceText(*grid, item);
        return fits;
    }

    // A stop's vote or pick (2026-12-09, the Online: What's Next workshop, q-stops "next"): the grid it is sent with, kept as
    // the base of what the stop delivers to this player (no fit check: the host plans each item against it, and what does
    // not fit goes to the team box or the shared Naira). Retries keep the same base.
    std::optional<online_inventory::Inventory> GuestGrid(std::uint32_t request) {
        if (failed_ || ctx_.host || !request || request < ownRequest_) return std::nullopt;
        if (request == ownRequest_) return ownGrid_;
        const auto grid = ReadOwn();
        if (!grid) return std::nullopt;
        ownRequest_ = request;
        ownGrid_ = grid;
        return grid;
    }
    // This machine's own grid now (the host's ammo for its own guns from a stop).
    std::optional<online_inventory::Inventory> OwnGrid() { return ReadOwn(); }

    bool CanPurchase(int seat, const online_intermission::Action& action, const rm::ItemGrant& expected, const char** why = nullptr) {
        if (why) *why = kUnread;
        if (failed_ || !ctx_.host || !Live() || seat < 0 || seat >= netprobe::GroupSize() || deliveries_[seat] ||
            (seat == 0 && action.inventoryRevision) ||
            (seat != 0 && (!action.inventoryRevision || !online_inventory::ValidateInventoryShape(action.buyerGrid)))) return false;
        const auto grid = seat == 0 ? ReadOwn() : std::optional{action.buyerGrid};
        if (!grid) return false;
        const auto target = MakeTarget(seat == 0, *grid, expected, why);
        if (!target) return false;
        prepared_ = Prepared{seat, action.inventoryRevision, expected.game_item, expected.count, *grid, *target};
        return true;
    }

    // After the real core commits Purchase, require the actual pending batch to
    // match preflight exactly; only then submit an owner-local transaction.
    bool Begin(int seat, std::uint32_t snapshot, const online_run::GrantBatch& grants) {
        if (failed_ || !ctx_.host || seat < 0 || seat >= netprobe::GroupSize() || deliveries_[seat] || !prepared_ || !Live() || !grants.revision ||
            seat != prepared_->seat || snapshot != prepared_->snapshot || grants.items.size() != 1 ||
            grants.items[0].game_item != prepared_->item || grants.items[0].count != prepared_->count) return false;
        const auto status = netprobe::GetInventoryExchangeStatus();
        if (!status.armed || !status.localIsHost || status.epoch != ctx_.epoch ||
            (seat != 0 && (status.settled < 2 || status.settled == UINT32_MAX || status.commandPending))) return false;
        const std::uint32_t revision = seat == 0 ? localRevision_ + 1 : status.settled + 1;  // after a refusal too (A2)
        if (revision < 3 || (seat == 0 && localRevision_ == UINT32_MAX)) return false;
        auto& delivery = deliveries_[seat];
        delivery = PendingDelivery{revision, GetTickCount64(), *prepared_};
        prepared_.reset();
        if (seat != 0 && !netprobe::BeginInventoryCommand(delivery->prepared.target)) {
            delivery.reset();
            return false;
        }
        if (seat != 0) netprobe::SendInventoryCommand();
        return true;
    }

    online_stage::Delivery Poll(int seat) {
        using online_stage::Delivery;
        if (failed_ || !ctx_.host || !Live() || seat < 0 || seat >= netprobe::GroupSize() || !deliveries_[seat]) return Delivery::Failed;
        auto& delivery = deliveries_[seat];
        // M11b A2 (2026-11-29): a delivery that cannot finish is dropped for that seat (the caller refunds it) instead of
        // ending the online stage; a lost exchange still ends it.
        if (GetTickCount64() - delivery->started >= 30000) return Drop(seat, "shop inventory delivery timed out");
        if (seat != 0) {
            const auto status = netprobe::GetInventoryExchangeStatus();
            if (!status.armed || status.epoch != ctx_.epoch) { Fail("guest shop exchange was lost"); return Delivery::Failed; }
            // An earlier refusal (the reward's) is not this one's: only the answer to this revision counts.
            if (status.settled < delivery->revision) return Delivery::Pending;
            if (status.settled != delivery->revision) return Drop(seat, "guest shop revision changed");
            if (status.rejected || status.acknowledged != delivery->revision) return Drop(seat, "guest shop delivery was rejected");
            delivery.reset();
            return Delivery::Confirmed;
        }
        auto& prepared = delivery->prepared;
        const auto applied = ApplyOnlineInventoryCommand(prepared.target, ctx_.epoch, delivery->revision, ctx_.generation,
                                                         true, &OnlineIntermissionInventory::Guard, this, &prepared.base);
        if (applied.status == OnlineInventoryApplyStatus::ChangedBeforeApply) {
            const auto current = ReadOwn();
            const rm::ItemGrant item{prepared.item, prepared.count, "shop"};
            const auto target = current ? MakeTarget(true, *current, item) : std::nullopt;
            if (!current || !target) return Drop(seat, "host inventory changed and the item no longer fits");
            prepared.base = *current;
            prepared.target = *target;
            return Delivery::Pending;
        }
        if (applied.status != OnlineInventoryApplyStatus::Applied && applied.status != OnlineInventoryApplyStatus::AlreadyApplied) {
            RM_LOGW("online shop: local inventory revision %u refused: %s", delivery->revision, applied.reason);
            if (applied.status == OnlineInventoryApplyStatus::PartialOrInterrupted) {
                Fail("host shop inventory was written in part");  // some of it arrived: no refund
                return Delivery::Failed;
            }
            return Drop(seat, "host shop inventory could not be applied");
        }
        localRevision_ = delivery->revision;
        delivery.reset();
        return Delivery::Confirmed;
    }

private:
    struct Prepared {
        int seat = -1;
        std::uint32_t snapshot = 0;
        std::int64_t item = -1;
        int count = 0;
        online_inventory::Inventory base{}, target{};
    };
    static constexpr const char* kUnread = "the inventory could not be read";
    static constexpr const char* kChanged = "the inventory changed while it was read";
    struct PendingDelivery {
        std::uint32_t revision = 0;
        ULONGLONG started = 0;
        Prepared prepared;
    };
    static bool Guard(void* opaque, std::uint64_t epoch, std::uint32_t revision,
                      int generation, std::uintptr_t player) {
        const auto* self = static_cast<const OnlineIntermissionInventory*>(opaque);
        if (!self || revision < 3 || epoch != self->ctx_.epoch || generation != self->ctx_.generation ||
            !g || g->disabled.load(std::memory_order_relaxed) || !g->match.inMatch ||
            g->matchGeneration != generation || !IsOnlineMercenaries() || !director::NativeSpawnsBlocked() ||
            !player || engine::LocalPlayer() != player || engine::HumanPlayerSlot(player) < 0 ||
            ReadOr<std::int32_t>(player + re5::off::kPlayerControl, -1) != 0 || !ReadMercTimer().recent ||
            !OnlineRemoteCachesDisjoint(player)) return false;
        const auto arena = netprobe::GetArenaExchangeStatus();
        const auto inventory = netprobe::GetInventoryExchangeStatus();
        const auto group = netprobe::CurrentGroup();
        const int peer = group.Pair() ? self->ctx_.peer : online_roster::Destination(group, netprobe::CurrentPeer());
        return arena.armed && arena.localIsHost == self->ctx_.host && arena.localSlot == self->ctx_.local &&
            arena.peerSlot == peer && arena.localReady && arena.peerReady && arena.hasSnapshot &&
            !arena.snapshotStale && arena.snapshot.epoch == epoch && arena.snapshot.phase == netprobe::ArenaPhase::Cleared &&
            inventory.armed && inventory.epoch == epoch &&
            netprobe::GetHandshakeStatus().compatibility == netprobe::Compatibility::Compatible;
    }
    bool Live() const {
        const auto player = engine::LocalPlayer();
        return Guard(const_cast<OnlineIntermissionInventory*>(this), ctx_.epoch, 3, ctx_.generation, player);
    }
    std::optional<online_inventory::Inventory> ReadOwn() {
        const auto player = engine::LocalPlayer();
        OnlineInventoryLocalView view;
        if (!Guard(this, ctx_.epoch, 3, ctx_.generation, player) || !ReadOnlineInventoryLocal(player, view) ||
            !Guard(this, ctx_.epoch, 3, ctx_.generation, player)) return std::nullopt;
        return view.cells;
    }
    // `why` (when given) names the check that refused, for the log: every refusal reads "no room" to the player, and on
    // 2026-12-09 (lobby 243750444682252) the guest's Flash Rounds were refused from the team box nine times, with cells
    // free by the log's own count, and nothing said which check it was.
    std::optional<online_inventory::Inventory> MakeTarget(bool localOwner, const online_inventory::Inventory& grid,
                                                         const rm::ItemGrant& item, const char** why = nullptr) {
        const auto no = [why](const char* reason) -> std::optional<online_inventory::Inventory> {
            if (why) *why = reason;
            return std::nullopt;
        };
        if (item.game_item <= 0 || item.game_item > 0xffff ||
            item.count <= 0 || item.count > online_inventory::kMaxCount) return no("its id or count is out of range");
        const std::uint32_t id = start_items::DeliveredRecord(item.game_item);  // the grenade launcher's own record
        const auto make = MakeItemId(id);
        if (!id || !OnlineDeliverableRecord(ItemRecord(make), make))  // M11b B5: content guns too
            return no("the game's record of the item cannot be given online");
        rm::ItemGrant delivered = item;
        delivered.game_item = id;
        const OnlineGuestStacks stacks(!localOwner);  // the guest's slots hold what its own build makes them hold
        OnlineInventoryLocalView view;
        if (localOwner) {
            if (!ReadOnlineInventoryLocal(engine::LocalPlayer(), view)) return no(kUnread);
            if (view.cells != grid) return no(kChanged);
        } else view = ProvisionalOnlineGuestView(grid);
        OnlineStartingGridRules rules{&view, 0, 0};
        const auto target = online_stage::PlanRewardGrid(grid, {delivered}, OnlineStartingItemCapacity, &rules,
                                                        localOwner ? CanCreateOnlineRewardItem : nullptr, OnlineNewRecordCapacity);
        if (!target) return no("the reward planner found no place (a capacity or creation rule)");
        if (target->overflowCounts.front() != 0) return no("no free cell or stack takes all of it");
        OnlineInventoryRulesContext itemRules{&view};
        const auto plan = online_inventory::PlanInventory(grid, target->target, true, true, OnlineInventoryLocalRule, &itemRules);
        if (!plan.ok()) return no("the inventory change could not be planned (a cell rule)");
        if (localOwner) {
            for (std::size_t i = 0; i < plan.count; ++i) {
                const auto& op = plan.operations[i];
                if (op.kind == online_inventory::OperationKind::Update &&
                    (view.maxima[op.cell] < 0 || op.desired.count > view.maxima[op.cell])) return no("a stack would go over its size");
            }
            // The apply's own check (ApplyInventory): a new cell beside full stacks of its item is made, as solo's GiveItem
            // makes it (2026-12-22: a second herb or spray was refused here whenever one was held, and went to storage).
            if (online_inventory::FindCreateMergeRisk(plan, grid, view.maxima, OnlineHiddenItems(view)))
                return no("a new cell would join a stack of its item with room, or one outside the nine cells");
        }
        return target->target;
    }
    online_stage::RewardOwnerApply ApplyGuest(const online_inventory::Inventory& base,
                                              const online_inventory::Inventory& target,
                                              std::uint32_t revision) {
        using online_stage::RewardOwnerApply;
        const auto additions = OnlineItemAdditions(base, target);
        if (!additions || !Guard(this, ctx_.epoch, revision, ctx_.generation, engine::LocalPlayer())) return RewardOwnerApply::Refused;
        const auto player = engine::LocalPlayer();
        OnlineInventoryLocalView current;
        if (!ReadOnlineInventoryLocal(player, current)) return RewardOwnerApply::Pending;
        if (!Guard(this, ctx_.epoch, revision, ctx_.generation, player)) return RewardOwnerApply::Refused;
        OnlineStartingGridRules rules{&current, 0, 0};
        std::vector<rm::ItemGrant> requested;
        for (const auto& add : *additions) requested.push_back({add.item, add.count, "shop"});
        const auto rebased = online_stage::PlanRewardGrid(current.cells, requested, OnlineStartingItemCapacity,
                                                         &rules, CanCreateOnlineRewardItem, OnlineNewRecordCapacity);
        if (!rebased || std::any_of(rebased->overflowCounts.begin(), rebased->overflowCounts.end(),
                                    [](int count) { return count != 0; })) return RewardOwnerApply::Refused;
        const auto applied = ApplyOnlineInventoryCommand(rebased->target, ctx_.epoch, revision, ctx_.generation,
                                                         true, &OnlineIntermissionInventory::Guard, this, &current.cells);
        if (applied.status == OnlineInventoryApplyStatus::Applied || applied.status == OnlineInventoryApplyStatus::AlreadyApplied)
            return RewardOwnerApply::Applied;
        if (applied.status == OnlineInventoryApplyStatus::ChangedBeforeApply) return RewardOwnerApply::Pending;
        RM_LOGW("online shop: guest inventory revision %u refused: %s", revision, applied.reason);
        return applied.status == OnlineInventoryApplyStatus::PartialOrInterrupted ? RewardOwnerApply::Partial
                                                                                   : RewardOwnerApply::Refused;
    }
    bool RejectCommand(std::uint32_t revision, const char* reason) {
        if (netprobe::ResolveInventoryCommand(revision, false)) netprobe::SendInventoryAcknowledgement();
        return Fail(reason);
    }
    bool Fail(const char* reason) {
        if (!failed_) RM_LOGW("online shop: %s", reason);
        failed_ = true;
        return false;
    }
    // One seat's delivery given up; the next purchase may go on (dropped(seat) tells the caller to refund).
    online_stage::Delivery Drop(int seat, const char* reason) {
        RM_LOGW("online shop: seat %d's delivery dropped: %s", seat, reason);
        deliveries_[static_cast<std::size_t>(seat)].reset();
        dropped_[static_cast<std::size_t>(seat)] = true;
        return online_stage::Delivery::Failed;
    }
public:
    // Whether the last Failed for `seat` was a dropped delivery (to refund) rather than the exchange's end; read once.
    bool TakeDropped(int seat) {
        if (seat < 0 || seat >= netprobe::GroupSize()) return false;
        return std::exchange(dropped_[static_cast<std::size_t>(seat)], false);
    }
    // This PC's bag is in no request or delivery of this shop now (none planned against it, none on its way, the guest's no
    // request sent yet): a gun can be put in it without changing a bag a request was sent with (RestockAtClear).
    bool OwnBagIdle() const {
        if (failed_) return false;
        if (ctx_.host) return !deliveries_[0] && !(prepared_ && prepared_->seat == 0);
        return ownRequest_ == 0 && !ownGrid_;
    }
private:
    std::array<bool, 4> dropped_{};
    OnlineRewardGridGuardContext ctx_;
    bool failed_ = false;
    std::array<double, online_roster::kMaxPeers> nextSend_{};
    double nextGridRead_ = 0.0;
    std::uint32_t localRevision_ = 2, ownRequest_ = 0, noPlaceLogged_ = 0;
    ULONGLONG guestCommandStarted_ = 0;
    std::optional<online_inventory::Inventory> ownGrid_;
    std::optional<Prepared> prepared_;
    std::array<std::optional<PendingDelivery>, 4> deliveries_{};
};
