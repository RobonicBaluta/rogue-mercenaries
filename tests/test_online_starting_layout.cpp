#include <catch_amalgamated.hpp>

#include <algorithm>
#include <string>

#include "../adapters/re5/src/online_inventory_native.h"
#include "../adapters/re5/src/online_starting_layout.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"

using namespace rmre5::online_inventory;
namespace {
bool Keep(void*, const Cell& c) { return c.equipped || c.item == 0x0101 || c.item == 0x0201; }
std::uint16_t Capacity(void*, std::uint16_t item) { return item == 0x0201 ? 50 : item == 0x0304 ? 1 : 0; }
Inventory Initial() {
    Inventory i{};
    i[0] = {0x0102, 12, 0, 0, true};
    i[1] = {0x0201, 30, 0, 0, false};
    i[2] = {0x0101, 0, 0, 0, false};
    i[3] = {0x0106, 4, 0, 0, false};
    return i;
}
}

TEST_CASE("Online starting layout preserves the held weapon and local essential cells", "[online][online_starting_layout]") {
    const auto input = Initial();
    const auto result = MakeStartingLayout(input, {{0x0201, 10}, {0x0304, 1}}, Keep, Capacity);
    REQUIRE(result);
    CHECK((*result)[0] == input[0]);
    CHECK((*result)[1].count == 40);
    CHECK((*result)[2] == input[2]);
    CHECK((*result)[3].item == 0x0304);
    CHECK(input == Initial());
}

// 2026-11-30 (S.T.A.R.S. Rebecca's kit, two green herbs, could not start online: `a starting item over its stack's size`):
// a starting item over its stack's size fills its kept stack, then takes cells of its own, as offline.
TEST_CASE("Online starting layout gives a starting item over its stack's size cells of its own", "[online][online_starting_layout]") {
    const auto input = Initial();
    // Two sprays, one to a cell: two cells.
    const auto sprays = MakeStartingLayout(input, {{0x0304, 2}}, Keep, Capacity);
    REQUIRE(sprays);
    CHECK(std::count_if(sprays->begin(), sprays->end(), [](const Cell& c) { return c.item == 0x0304 && c.count == 1; }) == 2);
    CHECK((*sprays)[0] == input[0]);
    // Rounds past the kept stack: it fills to its 50, the rest in a cell of its own.
    const auto rounds = MakeStartingLayout(input, {{0x0201, 21}}, Keep, Capacity);
    REQUIRE(rounds);
    CHECK((*rounds)[1].count == 50);
    CHECK(std::count_if(rounds->begin(), rounds->end(), [](const Cell& c) { return c.item == 0x0201 && c.count == 1; }) == 1);
    // A second addition of the item tops up the first one's new cell before it takes another.
    const auto twice = MakeStartingLayout(input, {{0x0201, 30}, {0x0201, 25}}, Keep, Capacity);
    REQUIRE(twice);
    CHECK((*twice)[1].count == 50);
    CHECK(std::count_if(twice->begin(), twice->end(), [](const Cell& c) { return c.item == 0x0201; }) == 2);
    CHECK(std::count_if(twice->begin(), twice->end(), [](const Cell& c) { return c.item == 0x0201 && c.count == 35; }) == 1);
    // More than the free cells hold: refused, naming the item.
    const char* why = nullptr;
    std::uint16_t item = 0;
    CHECK_FALSE(MakeStartingLayout(input, {{0x0304, 7}}, Keep, Capacity, nullptr, &why, &item));
    REQUIRE(why);
    CHECK(std::string(why) == "no free cell");
    CHECK(item == 0x0304);
}

// 2026-12-20 (Leon's Matilda, his outfit's 50 rounds and the perk's 30): the costume's stack goes (the outfit hands over its
// own count) and its cell takes one of the two new ones. The fullest, or the game would add the other's rounds to it.
TEST_CASE("Online starting layout puts the fullest of an item's stacks where the costume's was", "[online][online_starting_layout]") {
    const KeepStartingItem heldOnly = [](void*, const Cell& c) { return c.equipped; };
    auto input = Initial();
    input[1] = {};
    input[2] = {0x0201, 50, 0, 0, false};
    const auto result = MakeStartingLayout(input, {{0x0201, 50}, {0x0201, 30}}, heldOnly, Capacity);
    REQUIRE(result);
    CHECK((*result)[2].count == 50);
    CHECK((*result)[1].item == 0x0201);
    CHECK((*result)[1].count == 30);
    const FindItemRule rule = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule r;
        r.id = id;
        r.maxCount = 50;
        r.allowed = r.modelAvailable = r.allowEmptyCount = true;
        return r;
    };
    CHECK(PlanInventory(input, *result, true, true, rule).ok());
}

TEST_CASE("Online starting layout refuses ambiguous or impossible proposals", "[online][online_starting_layout]") {
    const auto input = Initial();
    CHECK_FALSE(MakeStartingLayout(input, {{0xFFFF, 1}}, Keep, Capacity));
    CHECK_FALSE(MakeStartingLayout(input, {{0x0102, 1}}, Keep, Capacity));
    auto noHeld = input;
    noHeld[0] = {};
    CHECK_FALSE(MakeStartingLayout(noHeld, {}, Keep, Capacity));
    auto duplicate = input;
    duplicate[4] = duplicate[1];
    CHECK_FALSE(MakeStartingLayout(duplicate, {{0x0201, 1}}, Keep, Capacity));
    CHECK_FALSE(MakeStartingLayout(input, {}, nullptr, Capacity));
}

TEST_CASE("Online owner Hydra preserves native tune and carries one reserve magazine", "[online][online_starting_layout]") {
    Inventory guest{};
    auto held = kMaxHydra;
    held.equipped = true;
    guest[3] = held;
    CHECK(MissingHydraReserve(guest) == 10);
    guest[4] = {kHydraShells, 7, 0, 0, false};
    CHECK(MissingHydraReserve(guest) == 3);
    guest[8] = {kHydraShells, 4, 0, 0, false};
    CHECK(MissingHydraReserve(guest) == 0);
    const auto keep = [](void*, const Cell& c) { return c.equipped || c.item == kHydraShells; };
    const auto result = MakeStartingLayout(guest, {}, keep, Capacity);
    REQUIRE(result);
    CHECK(*result == guest);
    CHECK(((*result)[3] == Cell{0x0119, 10, 0x0601000B, 0x02000000, true}));
    const auto rules = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule rule;
        rule.id = id;
        rule.allowed = rule.modelAvailable = true;
        rule.maxCount = id == kHydraShells ? 30 : 10;
        if (id == kMaxHydra.item) rule.maxLevels = {11, 0, 1, 6, 0, 0, 0, 2};
        return rule;
    };
    REQUIRE(PlanInventory(guest, *result, true, true, rules).ok());
    auto changed = *result;
    ++changed[3].levels0;
    CHECK_FALSE(PlanInventory(guest, changed, true, true, rules).ok());
}

TEST_CASE("The native pistol swap leaves the previous weapon eligible for clearing", "[online][online_starting_layout]") {
    const auto holstered = DecodeNativeEquipped(2);
    const auto held = DecodeNativeEquipped(1);
    REQUIRE(holstered.has_value());
    REQUIRE(held.has_value());
    CHECK_FALSE(*holstered);
    CHECK(*held);
    CHECK_FALSE(DecodeNativeEquipped(3).has_value());

    Inventory sheva{};
    sheva[0] = {0x0201, 50, 0, 0, false};
    sheva[1] = {0x0120, 13, 0, 0, *holstered};
    sheva[2] = {0x0202, 150, 0, 0, false};
    sheva[3] = {0x0102, 40, 0, 0, *held};
    sheva[4] = {0x0103, 260, 0, 0, false};
    sheva[5] = {0x0304, 1, 0, 0, false};
    sheva[6] = {0x010E, 1, 0, 0, false};
    const auto target = MakeStartingLayout(sheva, {}, Keep, Capacity);
    REQUIRE(target);
    const auto rules = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule rule;
        rule.id = id;
        rule.allowed = id == 0x0102 || id == 0x0201;
        rule.modelAvailable = true;
        rule.maxCount = 50;
        return rule;
    };
    const auto plan = PlanInventory(sheva, *target, true, true, rules);
    REQUIRE(plan.ok());
    REQUIRE(plan.count == 5);
    CHECK(plan.operations[0].kind == OperationKind::Clear);
    CHECK(plan.operations[0].expected.item == 0x0120);
    CHECK((*target)[3] == sheva[3]);
    CHECK((*target)[0] == sheva[0]);
}

TEST_CASE("reward rebasing accepts only additive non-equipped changes", "[online][online_reward_grid]") {
    const auto before = Initial();
    auto requested = before;
    requested[1].count += 10;
    requested[4] = {0x0304, 1, 0, 0, false};
    const auto additions = rmre5::online_stage::RewardAdditions(before, requested);
    REQUIRE(additions);
    REQUIRE(additions->size() == 2);
    CHECK((*additions)[0].item == 0x0201);
    CHECK((*additions)[0].count == 10);
    CHECK((*additions)[1].item == 0x0304);
    SECTION("removing a previous item") { requested[3] = {}; }
    SECTION("switching the equipped item") { requested[0].equipped = false; }
    SECTION("changing weapon ammunition in hand") { --requested[0].count; }
    SECTION("changing upgrade bytes") { ++requested[0].levels0; }
    SECTION("decreasing a stack") { requested[1].count = 29; }
    SECTION("adding an equipped item") { requested[4] = {0x0103, 1, 0, 0, true}; requested[0].equipped = false; }
    CHECK_FALSE(rmre5::online_stage::RewardAdditions(before, requested));
}

namespace {
struct RewardWireState {
    rmre5::netprobe::InventoryExchangeStatus status;
    std::optional<rmre5::online_inventory::Message> command;
    std::optional<rmre5::online_inventory::Message> incomingSnapshot;
    std::optional<Inventory> outgoingCommand;
    std::optional<Inventory> snapshot;
    int commandAccepts = 0, commandRejects = 0, ackSends = 0;
};
struct RewardWire {
    RewardWireState* state = nullptr;
    auto Status() const { return state->status; }
    auto PendingSnapshot() const { return state->incomingSnapshot; }
    bool ResolveSnapshot(std::uint32_t revision, bool accepted) {
        if (!state->incomingSnapshot || state->incomingSnapshot->revision != revision || !accepted) return false;
        state->incomingSnapshot.reset(); return true;
    }
    bool BeginSnapshot(const Inventory& i) { state->snapshot = i; state->status.snapshotPending = true; return true; }
    auto PendingCommand() const { return state->command; }
    bool ResolveCommand(std::uint32_t r, bool accepted) {
        if (!state->command || state->command->revision != r) return false;
        if (accepted) { ++state->commandAccepts; state->status.acknowledged = r; }
        else { ++state->commandRejects; state->status.rejected = true; }  // as the real status: the last answer
        state->status.settled = r;
        state->command.reset();
        return true;
    }
    bool SendAcknowledgement() { ++state->ackSends; return true; }
    bool SendSnapshotAcknowledgement() { return true; }
    bool SendCommand() { return true; }
    bool SendSnapshot() { return true; }
    bool BeginCommand(const Inventory& i) { state->outgoingCommand = i; return true; }
};
bool KeepAll(void*, const Cell&) { return true; }
}

TEST_CASE("guest reward command preserves newer owner inventory and waits for readback", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    RewardWireState wire;
    wire.status.armed = true; wire.status.localIsHost = false;
    wire.status.epoch = 55; wire.status.snapshotAcknowledged = 2;
    Inventory live = Initial();
    const auto original = live;
    auto proposed = original;
    proposed[1].count += 10;
    proposed[4] = {0x0304, 1, 0, 0, false};
    int attempts = 0, writes = 0;
    RewardGridCallbacks callbacks;
    callbacks.readOwn = [&]() -> std::optional<Inventory> { return live; };
    callbacks.applyGuest = [&](const Inventory& before, const Inventory& target, std::uint32_t revision) {
        ++attempts;
        if (revision != 2) return RewardOwnerApply::Refused;
        if (attempts == 1) return RewardOwnerApply::Pending; // in-flight native action
        const auto additions = RewardAdditions(before, target);
        if (!additions) return RewardOwnerApply::Refused;
        const auto current = live;
        const auto rebased = MakeStartingLayout(current, *additions, KeepAll, Capacity);
        if (!rebased) return RewardOwnerApply::Refused;
        // The real owner adapter validates this expected-before snapshot before
        // journaling and performs its own readback after the native writes.
        if (live != current) return RewardOwnerApply::Pending;
        ++writes; live = *rebased;
        return live == *rebased ? RewardOwnerApply::Applied : RewardOwnerApply::Refused;
    };
    BasicRewardGridDelivery<RewardWire> guest(55, false, callbacks, RewardWire{&wire});
    REQUIRE(guest.Tick(1));
    REQUIRE(wire.snapshot);
    CHECK(*wire.snapshot == original);
    wire.status.snapshotPending = false;
    wire.status.snapshotAcknowledged = 3;
    // Reload and pickup after revision 3: neither can be overwritten.
    live[0].count = 4;
    live[1].count = 20;
    live[4] = {0x0107, 2, 0, 0, false};
    rmre5::online_inventory::Message command;
    command.revision = 2; command.inventory = proposed;
    wire.command = command;
    REQUIRE(guest.Tick(2));
    CHECK(writes == 0);
    CHECK(wire.commandAccepts == 0);
    REQUIRE(wire.command); // the host command stays pending while settling
    live[1].count = 18; // another owner change while the action settles
    REQUIRE(guest.Tick(2.1));
    CHECK(attempts == 2);
    CHECK(writes == 1);
    CHECK(wire.commandAccepts == 1);
    CHECK(wire.ackSends == 1);
    CHECK(live[0].count == 4);
    CHECK(live[1].count == 28); // latest 18 + 10 reward, not old 30 + 10
    CHECK(live[4].item == 0x0107); // pickup preserved
    CHECK(live[5].item == 0x0304); // reward placed in the next free cell
    REQUIRE(guest.Tick(3.2));
    CHECK(writes == 1); // ACK retries never apply the grant again
}

TEST_CASE("guest reward grid waits for settling and rejects a stuck command", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    RewardWireState wire;
    wire.status.armed = true; wire.status.localIsHost = false;
    wire.status.epoch = 55; wire.status.snapshotAcknowledged = 2;
    int reads = 0, attempts = 0;
    Inventory live = Initial();
    RewardGridCallbacks callbacks;
    callbacks.readOwn = [&]() -> std::optional<Inventory> {
        return ++reads < 3 ? std::nullopt : std::optional(live);
    };
    callbacks.applyGuest = [&](const Inventory&, const Inventory&, std::uint32_t) {
        ++attempts; return RewardOwnerApply::Pending;
    };
    BasicRewardGridDelivery<RewardWire> guest(55, false, callbacks, RewardWire{&wire});
    REQUIRE(guest.Tick(0));
    REQUIRE(guest.Tick(1));
    CHECK_FALSE(wire.snapshot);
    REQUIRE(guest.Tick(2));
    REQUIRE(wire.snapshot);
    wire.status.snapshotPending = false; wire.status.snapshotAcknowledged = 3;
    rmre5::online_inventory::Message command;
    command.revision = 2; command.inventory = live;
    wire.command = command;
    REQUIRE(guest.Tick(3));
    CHECK(attempts == 1);
    CHECK(wire.commandAccepts == 0);
    // M11b A2: it never settled, so nothing was written: refused, and the guest goes on (the host pays it as Naira),
    // saying so again until the host hears it.
    CHECK(guest.Tick(8.1));
    CHECK(wire.commandRejects == 1);
    CHECK(wire.commandAccepts == 0);
    CHECK(live == Initial());
    const int acks = wire.ackSends;
    CHECK(guest.Tick(9.5));
    CHECK(wire.ackSends > acks);
}

TEST_CASE("a guest's reward write that stopped part way still ends the arena", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    RewardWireState wire;
    wire.status.armed = true; wire.status.localIsHost = false;
    wire.status.epoch = 55; wire.status.snapshotAcknowledged = 2;
    Inventory live = Initial();
    RewardGridCallbacks callbacks;
    callbacks.readOwn = [&]() -> std::optional<Inventory> { return live; };
    RewardOwnerApply answer = RewardOwnerApply::Partial;
    int told = 0;
    callbacks.applyGuest = [&](const Inventory&, const Inventory&, std::uint32_t) { return answer; };
    callbacks.guestRefused = [&] { ++told; };
    rmre5::online_inventory::Message command;
    command.revision = 2; command.inventory = live;
    SECTION("written in part") {
        BasicRewardGridDelivery<RewardWire> guest(55, false, callbacks, RewardWire{&wire});
        REQUIRE(guest.Tick(1));
        wire.status.snapshotPending = false; wire.status.snapshotAcknowledged = 3;
        wire.command = command;
        CHECK_FALSE(guest.Tick(2));
        CHECK(wire.commandRejects == 1);
        CHECK(told == 0);
    }
    SECTION("refused before any change") {
        answer = RewardOwnerApply::Refused;
        BasicRewardGridDelivery<RewardWire> guest(55, false, callbacks, RewardWire{&wire});
        REQUIRE(guest.Tick(1));
        wire.status.snapshotPending = false; wire.status.snapshotAcknowledged = 3;
        wire.command = command;
        CHECK(guest.Tick(2));
        CHECK(wire.commandRejects == 1);
        CHECK(told == 1);
        CHECK(guest.Tick(3));  // its own refusal on the exchange, the arena on
    }
    SECTION("a refusal it did not make is the end") {
        BasicRewardGridDelivery<RewardWire> guest(55, false, callbacks, RewardWire{&wire});
        REQUIRE(guest.Tick(1));
        wire.status.rejected = true;
        CHECK_FALSE(guest.Tick(2));
    }
}

TEST_CASE("reward plans preserve inventory and record overflow per grant", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    const std::vector<rm::ItemGrant> grants{{0x0201, 30, "reward"}, {0x0304, 3, "perk"}, {0x0201, 5, "perk"}};
    const auto before = Initial();
    const auto plan = PlanRewardGrid(before, grants, Capacity);
    REQUIRE(plan);
    CHECK(plan->target[0] == before[0]);
    CHECK(plan->target[1].count == 50);
    CHECK(plan->target[2] == before[2]);
    CHECK(plan->target[3] == before[3]);
    // The rest of a stack topped to its size is a cell of its own, and each spray (a stack of one) another (2026-12-22: a
    // held herb or spray sent the next one to storage with cells free); the later rounds top that new cell.
    CHECK(plan->target[4] == Cell{0x0201, 15, 0, 0, false});
    for (std::size_t i = 5; i < 8; ++i) CHECK(plan->target[i] == Cell{0x0304, 1, 0, 0, false});
    CHECK(Empty(plan->target[8]));
    CHECK(plan->overflowCounts == std::vector<int>{0, 0, 0});
    // Each create beside full stacks only, so the game's create makes a record for it (PlanInventory's AmbiguousStack).
    const FindItemRule sized = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule r;
        r.id = id;
        r.maxCount = Capacity(nullptr, id) ? Capacity(nullptr, id) : 100;
        r.allowed = r.modelAvailable = r.allowEmptyCount = true;
        return r;
    };
    CHECK(PlanInventory(before, plan->target, true, true, sized).ok());
    CHECK(before == Initial());
    SECTION("full grid leaves every record untouched") {
        auto full = before;
        for (std::size_t i = 4; i < full.size(); ++i) full[i] = {static_cast<std::uint16_t>(0x0400 + i), 1, 0, 0, false};
        full[1].count = 50;
        const auto result = PlanRewardGrid(full, grants, Capacity);
        REQUIRE(result);
        CHECK(result->target == full);
        CHECK(result->overflowCounts == std::vector<int>{30, 3, 5});
    }
    SECTION("duplicate stacks are never modified or created") {
        auto duplicate = before; duplicate[4] = duplicate[1];
        const auto result = PlanRewardGrid(duplicate, {{0x0201, 9, "reward"}}, Capacity);
        REQUIRE(result);
        CHECK(result->target == duplicate);
        CHECK(result->overflowCounts == std::vector<int>{9});
    }
    SECTION("a hidden matching record blocks creation") {
        const auto block = [](void*, std::uint16_t) { return false; };
        const auto result = PlanRewardGrid(before, {{0x0304, 1, "reward"}}, Capacity, nullptr, block);
        REQUIRE(result);
        CHECK(result->target == before);
        CHECK(result->overflowCounts == std::vector<int>{1});
    }
    SECTION("unknown item capacity is an error rather than overflow") {
        CHECK_FALSE(PlanRewardGrid(before, {{0xffff, 1, "reward"}}, Capacity));
    }
    SECTION("grenades in hand: none beside a stack of them with room, a cell of their own beside a full one") {
        const auto grenades = [](void*, std::uint16_t id) -> std::uint16_t { return id == 0x0106 ? 6 : Capacity(nullptr, id); };
        auto held = before;
        held[0].equipped = false;
        held[3].equipped = true;  // 0106 x4 in hand: the plan never changes the held cell
        const auto roomy = PlanRewardGrid(held, {{0x0106, 2, "shop"}}, grenades);
        REQUIRE(roomy);
        CHECK(roomy->target == held);
        CHECK(roomy->overflowCounts == std::vector<int>{2});
        held[3].count = 6;
        const auto full = PlanRewardGrid(held, {{0x0106, 2, "shop"}}, grenades);
        REQUIRE(full);
        CHECK(full->target[3] == held[3]);
        CHECK(full->target[4] == Cell{0x0106, 2, 0, 0, false});
        CHECK(full->overflowCounts == std::vector<int>{0});
    }
    SECTION("a new cell beside full stacks takes a new record's size; smaller than theirs, one cell only") {
        auto topped = before;
        topped[1].count = 50;
        const auto thirty = [](void*, std::uint16_t id) -> std::uint16_t { return id == 0x0201 ? 30 : Capacity(nullptr, id); };
        const auto small = PlanRewardGrid(topped, {{0x0201, 70, "reward"}}, Capacity, nullptr, nullptr, thirty);
        REQUIRE(small);
        CHECK(small->target[4] == Cell{0x0201, 30, 0, 0, false});
        CHECK(Empty(small->target[5]));
        CHECK(small->overflowCounts == std::vector<int>{40});
        const auto same = PlanRewardGrid(topped, {{0x0201, 70, "reward"}}, Capacity, nullptr, nullptr, Capacity);
        REQUIRE(same);
        CHECK(same->target[4] == Cell{0x0201, 50, 0, 0, false});
        CHECK(same->target[5] == Cell{0x0201, 20, 0, 0, false});
        CHECK(same->overflowCounts == std::vector<int>{0});
        // A later grant of the item in the same plan: the new cell holds a new record's 30, so the 5 stay out (the second
        // read: topped to 35 it was written in part, the record taking 30).
        const auto twice = PlanRewardGrid(topped, {{0x0201, 30, "reward"}, {0x0201, 5, "perk"}}, Capacity, nullptr, nullptr, thirty);
        REQUIRE(twice);
        CHECK(twice->target[4] == Cell{0x0201, 30, 0, 0, false});
        CHECK(Empty(twice->target[5]));
        CHECK(twice->overflowCounts == std::vector<int>{0, 5});
        // A new record bigger than the held stack (a build's stack size, the held slot not raised yet): one new cell at the
        // held size, never a second the game would add to the first.
        const auto seventyFive = [](void*, std::uint16_t id) -> std::uint16_t { return id == 0x0201 ? 75 : Capacity(nullptr, id); };
        const auto big = PlanRewardGrid(topped, {{0x0201, 100, "reward"}, {0x0201, 10, "perk"}}, Capacity, nullptr, nullptr, seventyFive);
        REQUIRE(big);
        CHECK(big->target[4] == Cell{0x0201, 50, 0, 0, false});
        CHECK(Empty(big->target[5]));
        CHECK(big->overflowCounts == std::vector<int>{50, 10});
        // The same size: a part-filled new cell is topped by a later grant before the next is made, the part one last.
        const auto split = PlanRewardGrid(topped, {{0x0201, 30, "reward"}, {0x0201, 40, "perk"}}, Capacity, nullptr, nullptr, Capacity);
        REQUIRE(split);
        CHECK(split->target[4] == Cell{0x0201, 50, 0, 0, false});
        CHECK(split->target[5] == Cell{0x0201, 20, 0, 0, false});
        CHECK(split->overflowCounts == std::vector<int>{0, 0});
        const auto none = [](void*, std::uint16_t) -> std::uint16_t { return 0; };
        const auto refused = PlanRewardGrid(topped, {{0x0201, 5, "reward"}}, Capacity, nullptr, nullptr, none);
        REQUIRE(refused);
        CHECK(refused->target == topped);
        CHECK(refused->overflowCounts == std::vector<int>{5});
    }
    SECTION("two stacks of one item, both full: the rest a cell of its own") {
        auto two = before;
        two[1].count = 50;
        two[4] = two[1];
        const auto result = PlanRewardGrid(two, {{0x0201, 9, "reward"}}, Capacity);
        REQUIRE(result);
        CHECK(result->target[1] == two[1]);
        CHECK(result->target[4] == two[4]);
        CHECK(result->target[5] == Cell{0x0201, 9, 0, 0, false});
        CHECK(result->overflowCounts == std::vector<int>{0});
    }
}

TEST_CASE("reward overflow is exposed only after verified owner delivery", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    RewardWireState wire;
    wire.status.armed = true; wire.status.localIsHost = true; wire.status.epoch = 55;
    // A full bag, so the rounds over the stack's size have nowhere to go (with a free cell they take one, 2026-12-22).
    const Inventory full = [] {
        Inventory i = Initial();
        for (std::size_t c = 4; c < i.size(); ++c) i[c] = {static_cast<std::uint16_t>(0x0400 + c), 1, 0, 0, false};
        return i;
    }();
    Inventory live = full;
    int writes = 0, applyAttempts = 0;
    RewardGridCallbacks callbacks;
    callbacks.readOwn = [&]() -> std::optional<Inventory> { return live; };
    callbacks.verifyEffects = [](int, const auto&, const auto&, const auto&) { return true; };
    callbacks.makePlan = [](int, const Inventory& grid, const auto&, const auto& grants) {
        const auto plan = PlanRewardGrid(grid, grants ? grants->items : std::vector<rm::ItemGrant>{}, Capacity);
        return RewardPlanningResult{plan ? RewardOwnerApply::Applied : RewardOwnerApply::Refused, plan};
    };
    callbacks.applyOwn = [&](const Inventory& target, const Inventory& before, std::uint32_t) {
        ++applyAttempts;
        if (applyAttempts == 1) { --live[1].count; return RewardOwnerApply::Pending; }
        REQUIRE(before == live);
        ++writes; live = target;
        return RewardOwnerApply::Applied;
    };
    BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
    auto delivery = host.Bind();
    rm::RunSnapshot selected{}; selected.reward_chosen = true;
    rmre5::online_reward::Offer offer{"item", "ammo", "AMMO", "", ""};
    rmre5::online_run::GrantBatch batch{1, {{0x0201, 30, "reward"}}};
    std::uint32_t revision = 0;
    REQUIRE(delivery.begin(0, offer, selected, batch, revision));
    REQUIRE(revision == 2);
    CHECK(delivery.poll(0, revision) == Delivery::Pending);
    CHECK(delivery.overflow(0, revision).empty());
    CHECK(writes == 0);
    REQUIRE(delivery.poll(0, revision) == Delivery::Confirmed);
    CHECK(writes == 1);
    CHECK(live[1].count == 50);
    CHECK(delivery.overflow(0, revision) == std::vector<int>{9});
    CHECK(delivery.poll(0, revision) == Delivery::Confirmed);
    CHECK(writes == 1);

    rmre5::online_inventory::Message snapshot; snapshot.revision = 3; snapshot.inventory = full;
    wire.incomingSnapshot = snapshot;
    REQUIRE(host.Tick(1));
    REQUIRE(delivery.begin(1, offer, selected, batch, revision));
    CHECK(delivery.poll(1, revision) == Delivery::Pending);
    REQUIRE(wire.outgoingCommand);
    CHECK((*wire.outgoingCommand)[1].count == 50);
    CHECK(delivery.overflow(1, revision).empty());
    wire.status.acknowledged = revision;
    CHECK(delivery.poll(1, revision) == Delivery::Confirmed);
    CHECK(delivery.overflow(1, revision) == std::vector<int>{10});
}

// M11b A2: a reward delivery that failed with nothing written says so (the results then pay it as Naira); a partial
// write does not. A guest's refusal says so too (2026-11-30): its own partial write ends its own arena instead.
TEST_CASE("A reward delivery that wrote nothing is known as such, a partial one is not", "[online][online_reward_grid]") {
    using namespace rmre5::online_stage;
    RewardWireState wire;
    wire.status.armed = true; wire.status.localIsHost = true; wire.status.epoch = 55;
    Inventory live = Initial();
    RewardOwnerApply ownResult = RewardOwnerApply::Refused;
    bool planRefused = false;
    RewardGridCallbacks callbacks;
    callbacks.readOwn = [&]() -> std::optional<Inventory> { return live; };
    callbacks.verifyEffects = [](int, const auto&, const auto&, const auto&) { return true; };
    callbacks.makePlan = [&](int, const Inventory& grid, const auto&, const auto& grants) {
        const auto plan = PlanRewardGrid(grid, grants ? grants->items : std::vector<rm::ItemGrant>{}, Capacity);
        if (planRefused) return RewardPlanningResult{RewardOwnerApply::Refused, std::nullopt};
        return RewardPlanningResult{plan ? RewardOwnerApply::Applied : RewardOwnerApply::Refused, plan};
    };
    callbacks.applyOwn = [&](const Inventory&, const Inventory&, std::uint32_t) { return ownResult; };
    rm::RunSnapshot selected{}; selected.reward_chosen = true;
    rmre5::online_reward::Offer offer{"item", "ammo", "AMMO", "", ""};
    rmre5::online_run::GrantBatch batch{1, {{0x0201, 30, "reward"}}};
    std::uint32_t revision = 0;

    SECTION("the host's own write refused before any change") {
        BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
        auto delivery = host.Bind();
        REQUIRE(delivery.begin(0, offer, selected, batch, revision));
        CHECK(delivery.poll(0, revision) == Delivery::Failed);
        CHECK(delivery.unapplied(0, revision));
        CHECK_FALSE(delivery.unapplied(1, revision));
    }
    SECTION("the host's own write stopped part way") {
        ownResult = RewardOwnerApply::Partial;
        BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
        auto delivery = host.Bind();
        REQUIRE(delivery.begin(0, offer, selected, batch, revision));
        CHECK(delivery.poll(0, revision) == Delivery::Failed);
        CHECK_FALSE(delivery.unapplied(0, revision));
    }
    SECTION("the guest's plan refused before anything was sent") {
        planRefused = true;
        BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
        auto delivery = host.Bind();
        rmre5::online_inventory::Message snapshot; snapshot.revision = 3; snapshot.inventory = Initial();
        wire.incomingSnapshot = snapshot;
        REQUIRE(host.Tick(1));
        REQUIRE(delivery.begin(1, offer, selected, batch, revision));
        CHECK(delivery.poll(1, revision) == Delivery::Failed);
        CHECK(delivery.unapplied(1, revision));
        CHECK_FALSE(wire.outgoingCommand);
    }
    SECTION("the guest refused a command it was sent: paid as Naira, the arena on") {
        BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
        auto delivery = host.Bind();
        rmre5::online_inventory::Message snapshot; snapshot.revision = 3; snapshot.inventory = Initial();
        wire.incomingSnapshot = snapshot;
        REQUIRE(host.Tick(1));
        REQUIRE(delivery.begin(1, offer, selected, batch, revision));
        CHECK(delivery.poll(1, revision) == Delivery::Pending);
        REQUIRE(wire.outgoingCommand);
        wire.status.rejected = true;
        wire.status.settled = revision;
        CHECK(host.Tick(2));
        CHECK(delivery.poll(1, revision) == Delivery::Failed);
        CHECK(delivery.unapplied(1, revision));
        CHECK(host.Tick(3));
    }
    SECTION("a refusal with no command of the host's out is still the end") {
        BasicRewardGridDelivery<RewardWire> host(55, true, callbacks, RewardWire{&wire});
        wire.status.rejected = true;
        CHECK_FALSE(host.Tick(1));
    }
}

// A supply perk's gun online (2026-11-29: the Deck's Wesker with Hand Cannon never started; the M500 among his starting
// items refused the whole start without a word).
TEST_CASE("Online starting layout makes a supply perk's gun a fresh gun and says why it refuses", "[online][online_starting_layout]") {
    Inventory wesker{};
    wesker[0] = {0x0201, 50, 0, 0, false};          // handgun ammo (kept)
    wesker[1] = {0x0110, 21, 0x01020304, 0, false};  // his native P8
    wesker[2] = {0x011B, 6, 0x00000102, 0, false};   // his native M500, tuned
    wesker[3] = {0x0119, 10, 0x0601000B, 0x02000000, true};  // the Hydra in hand
    wesker[4] = {0x0106, 5, 0, 0, false};
    const auto capacity = [](void*, std::uint16_t item) -> std::uint16_t {
        return item == 0x011B ? 5 : item == 0x0209 ? 12 : item == 0x0119 ? 10 : item == 0x0201 ? 50 : 0;
    };
    const char* why = nullptr;
    const auto result = MakeStartingLayout(wesker, {{0x011B, 5, true}, {0x0209, 6}}, Keep, capacity, nullptr, &why);
    REQUIRE(result);
    CHECK((*result)[0] == wesker[0]);
    CHECK((*result)[3] == wesker[3]);
    // The M500 in a cell the native one was not in (so it is cleared and a new one made, untuned, full), its rounds after.
    CHECK(((*result)[1] == Cell{0x011B, 5, 0, 0, false}));
    CHECK(((*result)[2] == Cell{0x0209, 6, 0, 0, false}));
    CHECK(std::count_if(result->begin(), result->end(), [](const Cell& c) { return c.item == 0x011B; }) == 1);
    const auto rules = [](void*, std::uint16_t id) -> std::optional<ItemRule> {
        ItemRule rule;
        rule.id = id;
        rule.allowed = rule.modelAvailable = rule.allowEmptyCount = true;
        rule.maxCount = 50;
        rule.maxLevels = {11, 6, 2, 6, 0, 0, 0, 2};
        return rule;
    };
    const auto plan = PlanInventory(wesker, *result, true, true, rules);
    REQUIRE(plan.ok());
    bool nativeCleared = false, freshMade = false;
    for (std::size_t i = 0; i < plan.count; ++i) {
        const auto& op = plan.operations[i];
        if (op.kind == OperationKind::Clear && op.cell == 2) nativeCleared = op.expected.item == 0x011B;
        if (op.kind == OperationKind::Create && op.cell == 1) freshMade = op.desired.item == 0x011B && op.desired.count == 5;
    }
    CHECK(nativeCleared);
    CHECK(freshMade);
    // The gun in hand is not given twice; a gun is never added to a stack.
    const auto same = MakeStartingLayout(wesker, {{0x0119, 10, true}}, Keep, capacity);
    REQUIRE(same);
    CHECK(std::count_if(same->begin(), same->end(), [](const Cell& c) { return c.item == 0x0119; }) == 1);
    // Refusals name their reason.
    why = nullptr;
    CHECK_FALSE(MakeStartingLayout(wesker, {{0x011B, 6, true}}, Keep, capacity, nullptr, &why));
    REQUIRE(why);
    CHECK(std::string(why) == "a starting item over its stack's size");
    Inventory full{};
    full[0] = {0x0119, 10, 0, 0, true};
    for (std::size_t i = 1; i < kCells; ++i) full[i] = {static_cast<std::uint16_t>(0x0300 + i), 1, 0, 0, false};
    why = nullptr;
    CHECK_FALSE(MakeStartingLayout(full, {{0x011B, 5, true}}, [](void*, const Cell&) { return true; }, capacity, nullptr, &why));
    REQUIRE(why);
    CHECK(std::string(why) == "no free cell for a gun");
    auto unarmed = wesker;
    unarmed[3].equipped = false;
    why = nullptr;
    CHECK_FALSE(MakeStartingLayout(unarmed, {}, Keep, capacity, nullptr, &why));
    REQUIRE(why);
    CHECK(std::string(why) == "no gun in hand");
}
