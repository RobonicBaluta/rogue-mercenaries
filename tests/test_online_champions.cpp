// Online champion fights (2026-11-29, the user's pick on the Online Co-op Decisions page: real bosses online once they are
// seen on both machines, champion fights until then): the host's session runs them where a boss would be, and the arena
// heartbeat carries the champion for both players' boss bar.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <set>

#include "../adapters/re5/src/combat_hud.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace aw = rmre5::netprobe::arena_wire;
namespace np = rmre5::netprobe;

namespace {
aw::Message ActiveArena() {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 1;
    m.snapshot.remaining = 1;
    m.snapshot.stage = 0;
    return m;
}

// The classes the host's director may spawn with adapter.json online_more_enemies (mod.cpp OnlineEnemyClasses).
std::vector<std::string> MoreEnemies(const Content& content) {
    std::vector<std::string> classes{"uEm10"};
    for (const int stage : rmre5::online_maps::ArenaPool(content)) {
        for (const auto& e : content.FindMapByStage(stage)->roster) {
            if (e.offline) continue;  // as the adapter's OnlineEnemyClasses (maps.json "offline": none shipped since 2026-12-28)
            if (e.weight > 0 && std::find(classes.begin(), classes.end(), e.unit_class) == classes.end()) classes.push_back(e.unit_class);
        }
    }
    return classes;
}

std::unique_ptr<HostSession> OnlineRun(const std::shared_ptr<const Content>& content, bool champions) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses(MoreEnemies(*content)).ok());
    REQUIRE(host->SetChampions(champions).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    return host;
}

void Command(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// Every enemy of the arena spawned and killed by the players; the arena finished, both players through results, rewards,
// shop and the vote, the next arena begun.
void PlayArena(HostSession& host, double& now) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host.ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
}
}  // namespace

TEST_CASE("The heartbeat carries a champion fight's champion for both players' boss bar", "[online][online_champions][combat_hud]") {
    auto m = ActiveArena();
    np::ArenaHud hud;
    hud.champion = np::ArenaChampion{2, 1, 3, 15000, 19200};
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23), 520 until the skill cues, 480 until the traits block (2026-12-21), 244 until the statuses (2026-11-30), 308 until his look, 316 until the guest's arrows, 320 until its rounds back, 340 until the elites, 380 until the skills, 388 until the stop block, 464 until the named guns, 472 until the perks at work
    CHECK(packet[aw::kChampionAt] == 1);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->champion);
    CHECK(*copy.snapshot.hud->champion == *hud.champion);
    // Without one the block is zero; a stray byte, more health than its most, no phase or a phase past its phases: refused.
    auto none = m;
    none.snapshot.hud->champion.reset();
    REQUIRE(aw::Encode(none, packet));
    for (std::size_t i = aw::kChampionAt; i < aw::kStatusAt; ++i) CHECK(packet[i] == 0);
    auto stray = packet;
    stray[aw::kChampionAt + 5] = 1;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    for (const auto& bad : {np::ArenaChampion{0, 1, 3, 20000, 19200}, np::ArenaChampion{0, 0, 3, 100, 200},
                            np::ArenaChampion{0, 4, 3, 100, 200}, np::ArenaChampion{0, 1, 3, 0, 0}}) {
        auto wrong = m;
        wrong.snapshot.hud->champion = bad;
        CHECK_FALSE(aw::Encode(wrong, packet));
    }
}

TEST_CASE("An online short run fights a champion at arena 4: the map's heavyweight at its health, its adds, its bar",
          "[online][online_champions]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = loaded.content;
    // The five online ones, then the New Enemies workshop's two heavyweights (2026-12-12), online too since 2026-12-23 (desk
    // new-enemies-online).
    REQUIRE(content->economy().champions.classes.size() == 7);
    for (const auto& c : content->economy().champions.classes) {
        INFO(c.unit_class);
        CHECK(c.online);
    }
    // Every online stage has its champion, an online one.
    for (const int stage : rmre5::online_maps::ArenaPool(*content)) {
        INFO(stage);
        const auto* champion = content->economy().champions.For(*content->FindMapByStage(stage), true);
        REQUIRE(champion != nullptr);
        CHECK(champion->online);
    }
    // Without champion fights arena 4 is a regular one.
    {
        auto host = OnlineRun(content, false);
        double now = 2.0;
        for (int arena = 1; arena < 4; ++arena) PlayArena(*host, now);
        CHECK(host->controller()->state().arena_index == 4);
        CHECK(host->Champion() == nullptr);
    }
    auto host = OnlineRun(content, true);
    double now = 2.0;
    for (int arena = 1; arena < 4; ++arena) {
        CHECK(host->Champion() == nullptr);
        PlayArena(*host, now);
    }
    REQUIRE(host->controller()->state().arena_index == 4);
    const auto* champion = host->Champion();
    REQUIRE(champion != nullptr);
    CHECK(champion == content->economy().champions.For(*content->FindMapByStage(host->controller()->PlannedMapKey())));
    CHECK(host->remaining() == 1);
    // It alone, at its health: its own times 1.5 (hp_mult), the short length's boss multiplier 1, co-op's 1.6.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    std::vector<SpawnRequest> first;
    for (double t = now; t < now + 30.0 && first.empty(); t += 1.0) first = host->Tick(t, players);
    REQUIRE(first.size() == 1);
    CHECK(first[0].boss);
    CHECK(first[0].unit_class == champion->unit_class);
    CHECK(first[0].hp == static_cast<int>(std::lround(std::lround(champion->hp * 1.5) * 1.6)));
    CHECK(host->ChampionHp() == first[0].hp);
    REQUIRE(host->Spawned(first[0].ticket));
    // The host reads its health: no bar before; past two thirds and one third it calls four of the map's Majini each time.
    CHECK_FALSE(host->CombatHud(now)->champion);
    CHECK(host->ObserveChampion(first[0].hp, first[0].hp, now) == 0);
    auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(hud->champion->phase == 1);
    CHECK(hud->champion->phases == 3);
    CHECK(hud->champion->hp == static_cast<std::uint32_t>(first[0].hp));
    CHECK(&content->economy().champions.classes[hud->champion->kind] == champion);
    const auto redPips = [&](double at) {
        const auto bar = host->CombatHud(at).value().champion.value();
        return rmre5::combathud::LitPhasePips(bar.phase, bar.phases);
    };
    CHECK(redPips(now) == 3);
    CHECK(host->ObserveChampion(first[0].hp / 2, first[0].hp, now + 1.0) == 4);
    CHECK(redPips(now + 1.0) == 2);
    CHECK(host->ObserveChampion(first[0].hp / 2, first[0].hp, now + 2.0) == 0);
    CHECK(redPips(now + 2.0) == 2);
    CHECK(host->ObserveChampion(first[0].hp / 4, first[0].hp, now + 3.0) == 4);
    CHECK(host->CombatHud(now + 3.0)->champion->phase == 3);
    CHECK(redPips(now + 3.0) == 1);
    std::vector<SpawnRequest> adds;
    for (double t = now + 4.0; t < now + 30.0 && adds.size() < 8; t += 1.0) {
        for (auto& r : host->Tick(t, players)) adds.push_back(r);
    }
    REQUIRE(adds.size() == 8);
    std::set<std::string> classes;
    for (const auto& a : adds) {
        CHECK(a.add);
        CHECK_FALSE(a.boss);
        CHECK(a.hp == 0);
        classes.insert(a.unit_class);
        REQUIRE(host->Spawned(a.ticket));
    }
    CHECK(classes == std::set<std::string>{"uEm10"});
    // The adds go, then the champion: the arena is done, the run with it (short ends at arena 4).
    for (const auto& a : adds) {
        KillEvent kill;  // as the champion's fall finishes them: nobody's kill (OnlineStageCombat::CountDeath)
        kill.now = now + 40.0;
        kill.by_player = false;
        kill.grant_seat_effects = false;
        CHECK(host->Killed(a.ticket, -1, kill).counted);
    }
    CHECK(host->remaining() == 1);
    KillEvent kill;
    kill.now = now + 41.0;
    kill.by_player = true;
    kill.enemy_class = champion->unit_class;
    REQUIRE(host->Killed(first[0].ticket, 0, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 42.0).ok());
}

// The champion block's twelve bytes since 2026-12-21 (the Online: the next steps workshop's B): flag, kind, phase and phases a
// nibble each, armor, health 2, its most 2, affixes, state, its network id 2.
TEST_CASE("The champion block carries a champion boss's affixes, state, armor and network id in its twelve bytes",
          "[online][online_champions][combat_hud]") {
    namespace oc = rmre5::online_champion;
    auto m = ActiveArena();
    np::ArenaHud hud;
    np::ArenaChampion champion{3, 2, 3, 40000, 65535};
    champion.affixes = 0x15;  // armored, regenerating, volatile
    champion.state = oc::kTitled | oc::kPaused;
    champion.armor = 128;
    champion.enemy = 0xBEEF;
    hud.champion = champion;
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    const auto* p = packet.data() + aw::kChampionAt;
    CHECK(aw::kChampionSize == 12);
    CHECK(p[0] == 1);
    CHECK(p[1] == 3);
    CHECK(p[2] == 0x23);
    CHECK(p[3] == 128);
    CHECK((p[4] | (p[5] << 8)) == 40000);
    CHECK((p[6] | (p[7] << 8)) == 65535);
    CHECK(p[8] == 0x15);
    CHECK(p[9] == (oc::kTitled | oc::kPaused));
    CHECK((p[10] | (p[11] << 8)) == 0xBEEF);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->champion);
    CHECK(*copy.snapshot.hud->champion == champion);
    // Past the 16-bit health, an affix or a state nobody knows: refused.
    auto big = champion;
    big.max = 70000;
    big.hp = 100;
    auto affix = champion;
    affix.affixes = 0x20;
    auto state = champion;
    state.state = 8;
    for (const auto& bad : {big, affix, state}) {
        auto wrong = m;
        wrong.snapshot.hud->champion = bad;
        CHECK_FALSE(aw::Encode(wrong, packet));
    }
    // A packet with such a byte is refused too.
    REQUIRE(aw::Encode(m, packet));
    auto stray = packet;
    stray[aw::kChampionAt + 8] = 0x40;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kChampionAt + 9] = 0x10;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
}

TEST_CASE("A champion's affixes as bits on the wire and back, in economy.json's order", "[online][online_champions]") {
    namespace oc = rmre5::online_champion;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& affixes = loaded.content->economy().champions.boss.affixes;
    REQUIRE(affixes.size() == std::size(oc::kAffixes));
    for (std::size_t i = 0; i < affixes.size(); ++i) {
        INFO(affixes[i]);
        CHECK(affixes[i] == oc::kAffixes[i]);
        CHECK(oc::AffixMask({affixes[i]}) == (1u << i));
    }
    CHECK(oc::AffixMask({"swift", "vampiric"}) == 0x0A);
    CHECK(oc::AffixMask({"vampiric", "swift", "swift"}) == 0x0A);
    CHECK(oc::AffixMask({"nonsense"}) == 0);
    CHECK(oc::AffixMask(affixes) == oc::kAllAffixes);
    CHECK(oc::AffixNames(0x0A) == std::vector<std::string>{"swift", "vampiric"});
    CHECK(oc::AffixNames(0).empty());
}

TEST_CASE("The guest's PC says the champion's title once, IS ENRAGED once, ARMOR BROKEN once, INVULNERABLE as each pause starts",
          "[online][online_champions]") {
    namespace oc = rmre5::online_champion;
    oc::GuestWatch watch;
    // A champion boss: its title once, on first sight.
    auto said = watch.Observe(7, 0x01, oc::kTitled, 255);
    CHECK(said.title);
    CHECK_FALSE(said.enraged);
    CHECK_FALSE(said.armorBroken);
    CHECK_FALSE(said.paused);
    CHECK(watch.enemy() == 7);
    CHECK_FALSE(watch.Observe(7, 0x01, oc::kTitled, 200).title);
    // Its pause: said as it starts, its end once, not while it lasts.
    said = watch.Observe(7, 0x01, oc::kTitled | oc::kPaused, 200);
    CHECK(said.paused);
    CHECK_FALSE(said.moving);
    said = watch.Observe(7, 0x01, oc::kTitled | oc::kPaused, 200);
    CHECK_FALSE(said.paused);
    said = watch.Observe(7, 0x01, oc::kTitled, 200);
    CHECK(said.moving);
    CHECK_FALSE(watch.Observe(7, 0x01, oc::kTitled, 200).moving);
    // Its armor gone: said once.
    CHECK(watch.Observe(7, 0x01, oc::kTitled, 0).armorBroken);
    CHECK_FALSE(watch.Observe(7, 0x01, oc::kTitled, 0).armorBroken);
    // Enraged: said once.
    CHECK(watch.Observe(7, 0x01, oc::kTitled | oc::kEnraged, 0).enraged);
    CHECK_FALSE(watch.Observe(7, 0x01, oc::kTitled | oc::kEnraged, 0).enraged);
    // Another champion starts over.
    said = watch.Observe(9, 0x00, oc::kTitled, 0);
    CHECK(said.title);
    CHECK(watch.enemy() == 9);
    // Without the armored affix, or armor never seen above zero: no ARMOR BROKEN.
    CHECK_FALSE(watch.Observe(9, 0x00, oc::kTitled, 0).armorBroken);
    oc::GuestWatch fresh;
    CHECK_FALSE(fresh.Observe(4, 0x01, oc::kTitled, 0).armorBroken);
    // A plain champion (no title): no title said.
    oc::GuestWatch plain;
    CHECK_FALSE(plain.Observe(5, 0, 0, 0).title);
    // Reset: the next sight is a first one.
    watch.Reset();
    CHECK(watch.Observe(9, 0x00, oc::kTitled, 0).title);
    // The guest's copy keeps its last point while the host's bar shows it alive.
    CHECK(oc::GuestKeepsLastPoint(true, 1));
    CHECK_FALSE(oc::GuestKeepsLastPoint(true, 0));
    CHECK_FALSE(oc::GuestKeepsLastPoint(false, 500));
}

// M11b B6 (2026-11-30): the host applies the elements, so the guest's tints take the enemies they hold from the heartbeat.
TEST_CASE("The heartbeat carries the enemies the host's elements hold for the guest's tints", "[online][online_champions][combat_hud]") {
    auto m = ActiveArena();
    np::ArenaHud hud;
    np::ArenaStatuses statuses;
    statuses.count = 3;
    statuses.list[0] = {0x0102, 1, 25};  // burning, 2.5 s left
    statuses.list[1] = {0x0104, 2, 50};  // poisoned
    statuses.list[2] = {0x0107, 3, 30};  // frozen
    hud.statuses = statuses;
    m.snapshot.hud = hud;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23)
    CHECK(packet[aw::kStatusAt] == 1);
    CHECK(packet[aw::kStatusAt + 1] == 3);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->statuses);
    CHECK(*copy.snapshot.hud->statuses == statuses);
    // A full list, its fifteen.
    auto full = m;
    full.snapshot.hud->statuses->count = np::ArenaStatuses::kMax;
    for (std::size_t i = 0; i < np::ArenaStatuses::kMax; ++i)
        full.snapshot.hud->statuses->list[i] = {static_cast<std::uint16_t>(0x0200 + i), 1, 10};
    REQUIRE(aw::Encode(full, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK(copy.snapshot.hud->statuses->count == np::ArenaStatuses::kMax);
    // None: the block is zero. A stray byte, an entry past the count, no enemy, an unknown status or no time: refused.
    auto none = m;
    none.snapshot.hud->statuses.reset();
    REQUIRE(aw::Encode(none, packet));
    for (std::size_t i = aw::kStatusAt; i < aw::kPacketSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Encode(m, packet));
    auto stray = packet;
    stray[aw::kStatusAt + 2] = 1;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kStatusAt + 4 + 3 * 4] = 9;  // past the count
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    for (const auto& bad : {np::ArenaStatus{0, 1, 10}, np::ArenaStatus{0x0102, 4, 10}, np::ArenaStatus{0x0102, 0, 10},
                            np::ArenaStatus{0x0102, 1, 0}}) {
        auto wrong = m;
        wrong.snapshot.hud->statuses->list[0] = bad;
        CHECK_FALSE(aw::Encode(wrong, packet));
    }
    auto over = m;
    over.snapshot.hud->statuses->count = np::ArenaStatuses::kMax + 1;
    CHECK_FALSE(aw::Encode(over, packet));
}

TEST_CASE("The online boss probe: its boss is arena 4's champion on any map, at a boss's health, named, with Majini adds",
          "[online][online_champions][boss_probe]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = loaded.content;
    // A developer's probe (adapter.json "online_boss_probe": 506): Wesker's Hangar.
    const MapDef* hangar = content->FindMapByStage(506);
    REQUIRE(hangar != nullptr);
    REQUIRE(hangar->boss);
    const EconomyConfig::Champions::Class wesker{hangar->boss->unit_class, hangar->boss->name, hangar->boss->hp};
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());  // the Town Majini alone, as without online_more_enemies
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBossChampion(wesker).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    // Every node where the boss would be is his fight, whichever map; the run map names him there and nowhere else.
    const auto view = host->controller()->Snapshot(1.0).run_map;
    REQUIRE(view.size() >= 4);
    for (std::size_t layer = 0; layer < view.size(); ++layer) {
        for (const auto& node : view[layer]) {
            INFO("layer " << layer << " stage " << node.map_key);
            CHECK(node.champion_name == (layer == 3 ? wesker.name : std::string()));
        }
    }
    double now = 2.0;
    for (int arena = 1; arena < 4; ++arena) {
        CHECK(host->Champion() == nullptr);
        PlayArena(*host, now);
    }
    REQUIRE(host->controller()->state().arena_index == 4);
    REQUIRE(host->Champion() != nullptr);
    CHECK(host->Champion()->unit_class == wesker.unit_class);
    CHECK(host->controller()->BossChampionNow());
    CHECK(host->remaining() == 1);
    // A boss's health: his own (no hp_mult), the short length's boss multiplier 1, co-op's 1.6.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    std::vector<SpawnRequest> first;
    for (double t = now; t < now + 30.0 && first.empty(); t += 1.0) first = host->Tick(t, players);
    REQUIRE(first.size() == 1);
    CHECK(first[0].boss);
    CHECK(first[0].unit_class == wesker.unit_class);
    CHECK(first[0].hp == static_cast<int>(std::lround(wesker.hp * 1.6)));
    REQUIRE(host->Spawned(first[0].ticket));
    // His bar carries the boss champion's own kind (no class of economy.json's champions), the guest names him from its probe.
    CHECK(host->ObserveChampion(first[0].hp, first[0].hp, now) == 0);
    const auto hud = host->CombatHud(now);
    REQUIRE(hud->champion);
    CHECK(hud->champion->kind == np::kBossChampionKind);
    CHECK(hud->champion->phases == 3);
    // The probe's boss is a boss, no champion boss: no title, no affixes, no pauses (2026-12-21).
    const auto probeView = host->controller()->ChampionBoss();
    CHECK((!probeView || !probeView->boss));
    CHECK(hud->champion->state == 0);
    CHECK(hud->champion->affixes == 0);
    // Past two thirds and one third: four adds each time, Town Majini only (the map's other classes cannot be made here).
    CHECK(host->ObserveChampion(first[0].hp / 2, first[0].hp, now + 1.0) == 4);
    CHECK(host->ObserveChampion(first[0].hp / 4, first[0].hp, now + 2.0) == 4);
    std::vector<SpawnRequest> adds;
    for (double t = now + 3.0; t < now + 30.0 && adds.size() < 8; t += 1.0) {
        for (auto& r : host->Tick(t, players)) adds.push_back(r);
    }
    REQUIRE(adds.size() == 8);
    for (const auto& a : adds) {
        CHECK(a.add);
        CHECK(a.unit_class == "uEm10");
        REQUIRE(host->Spawned(a.ticket));
        KillEvent kill;
        kill.now = now + 40.0;
        kill.by_player = false;
        kill.grant_seat_effects = false;
        CHECK(host->Killed(a.ticket, -1, kill).counted);
    }
    KillEvent kill;
    kill.now = now + 41.0;
    kill.by_player = true;
    kill.enemy_class = wesker.unit_class;
    REQUIRE(host->Killed(first[0].ticket, 0, kill).counted);
    CHECK(host->remaining() == 0);
    REQUIRE(host->FinishArena(now + 42.0).ok());
}

TEST_CASE("The boss probe's adds where the map's most common enemy cannot be made online: the most common that can",
          "[online][online_champions][boss_probe]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = loaded.content;
    // Last Platform (an online campaign area): more of uEm14 than of the Town Majini, and only the Majini made online
    // without online_more_enemies.
    const MapDef* platform = content->FindMapByStage(704);
    REQUIRE(platform != nullptr);
    const auto top = std::max_element(platform->roster.begin(), platform->roster.end(),
                                      [](const MapEnemy& a, const MapEnemy& b) { return a.weight < b.weight; });
    REQUIRE(top->unit_class != "uEm10");
    const MapBoss& boss = *content->FindMapByStage(506)->boss;
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool({704}).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host->SetChampions(true).ok());
    REQUIRE(host->SetBossChampion(EconomyConfig::Champions::Class{boss.unit_class, boss.name, boss.hp}).ok());
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 704, 1.0, "short").ok());
    double now = 2.0;
    for (int arena = 1; arena < 4; ++arena) PlayArena(*host, now);
    REQUIRE(host->controller()->PlannedMapKey() == 704);
    REQUIRE(host->controller()->BossChampionNow());
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    std::vector<SpawnRequest> first;
    for (double t = now; t < now + 30.0 && first.empty(); t += 1.0) first = host->Tick(t, players);
    REQUIRE(first.size() == 1);
    CHECK(first[0].unit_class == boss.unit_class);
    REQUIRE(host->Spawned(first[0].ticket));
    CHECK(host->ObserveChampion(first[0].hp / 2, first[0].hp, now + 1.0) == 4);
    std::vector<SpawnRequest> adds;
    for (double t = now + 2.0; t < now + 30.0 && adds.size() < 4; t += 1.0) {
        for (auto& r : host->Tick(t, players)) adds.push_back(r);
    }
    REQUIRE(adds.size() == 4);
    for (const auto& a : adds) CHECK(a.unit_class == "uEm10");
}
