// The perks and outfits that did less online than in solo (2026-12-21, the "Online: the next steps" workshop, its P: "the 29
// perks and 7 outfits"): each one played through the same kills, hits and heals in a solo run and in both seats of an online
// host's session, and what carries the guest's share to its PC (online_traits.h, netprobe::ArenaTraits, Move::Flash).
#include <catch_amalgamated.hpp>

#include <cstdio>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/online_traits.h"
#include "../adapters/re5/src/thrown_traits.h"
#include "test_support.h"

using namespace rm;
using rmre5::online_run::HostSession;
using rmre5::online_run::Player;
namespace aw = rmre5::netprobe::arena_wire;
namespace np = rmre5::netprobe;
namespace os = rmre5::online_specials;
namespace ot = rmre5::online_traits;

namespace {

std::string Num(double v) {
    char text[40];
    std::snprintf(text, sizeof(text), "%.6g", v);
    return text;
}

// What of a build the game side acts on for this PC's player online (SpecialsRun), in words.
std::string BuildWords(const SkinBuild& b) {
    std::string out = "stacks x" + Num(b.ammo_stack_mult);
    for (const auto& [id, n] : b.stack_max) out += " " + std::to_string(id) + "=" + std::to_string(n);
    for (const auto& [id, n] : b.stack_mult) out += " " + std::to_string(id) + "x" + Num(n);
    out += "; drops " + std::to_string(b.drops_as) + (b.drops_as_held_ammo ? " held" : "");
    for (const auto& [from, to] : b.pickup_as) out += " " + std::to_string(from) + ">" + std::to_string(to);
    for (const auto& [from, to] : b.items_as) out += " " + std::to_string(from) + "=>" + std::to_string(to);
    out += "; grabs " + std::to_string(b.break_grabs) + " snap " + Num(b.melee_execute_below) + " heals " + Num(b.heal_mult);
    out += "; regen " + Num(b.regen.after_seconds) + " " + Num(b.regen.per_second) + " " + Num(b.regen.cap);
    out += "; bolt " + std::to_string(b.overcharge.every) + " " + Num(b.overcharge.damage) + " " + Num(b.overcharge.width_m) + " " + Num(b.overcharge.range_m);
    out += "; grenade " + Num(b.grenade_damage) + " " + Num(b.grenade_blast_m) + " " + std::to_string(b.cluster_bomblets) + " " +
           Num(b.cluster_damage_fraction) + " mine " + Num(b.mine_damage) + " " + Num(b.mine_blast_m);
    out += "; fire " + std::to_string(b.incendiary_burns) + " flash " + std::to_string(b.flash_masked) + " " + Num(b.flash_extra_seconds);
    out += "; refill " + Num(b.kill_refill_chance) + " " + Num(b.kill_refill_fraction) + " fuel " + Num(b.fuel_regen_mult);
    for (const auto& [category, r] : b.empty_ammo_regen) out += " " + category + ":" + Num(r.seconds) + "/" + std::to_string(r.rounds);
    out += "; refund " + Num(b.special_refund_per_kill) + " take " + Num(b.supply_take_mult);
    for (const auto& [category, chance] : b.headshot_refund) out += " " + category + "~" + Num(chance);
    for (const CharmDef& c : b.charms) out += " " + c.id;
    return out;
}

// A run played through the same script: `kill` counts one enemy's death for the player and says what it gave them.
struct Side {
    std::function<KillOutcome(KillEvent)> kill;
    std::function<std::vector<ItemGrant>()> items;
    std::function<void(const std::function<void(RunController&)>&)> with;  // its player's run
};

// What the script gave the player, a line a step.
std::vector<std::string> Play(const Content& content, const Side& side, int kills) {
    std::vector<std::string> out;
    side.with([&](RunController& run) {
        out.push_back(BuildWords(run.state().character.build));
        std::vector<std::string> carried;
        for (const CharmDef& c : run.state().character.build.charms) carried.push_back(c.id);
        run.SetCarriedCharms(carried);
        run.ConsumeItemGrants();  // the start's (the guns and charms a run begins with): laid out by the start itself
        run.ConsumeHealRequests();
    });
    std::string shotgun, held;
    for (const WeaponBaseDef& w : content.weapons()) {
        if (w.category == WeaponCategory::Shotgun && w.enabled && shotgun.empty()) shotgun = w.id;
    }
    for (int n = 0; n < kills; ++n) {
        KillEvent kill;
        kill.now = 10.0 + n;  // a second apart: one chain
        kill.by_player = kill.grant_seat_effects = true;
        kill.enemy_class = "uEm10";
        kill.target_hp_max = 400.0;
        side.with([&](RunController& run) { held = run.state().weapons.empty() ? std::string() : run.state().weapons.front().base_id; });
        std::string kind;
        switch (n % 4) {
            case 0: kind = "gun", kill.weapon_id = held, kill.was_melee = false; break;
            case 1: kind = "melee", kill.was_melee = true; break;
            case 2: kind = "grenade", kill.grenade = true, kill.was_melee = false; break;
            default: kind = "headshot", kill.weapon_id = shotgun, kill.was_melee = false, kill.headshot = true; break;
        }
        const KillOutcome o = side.kill(kill);
        std::string line = std::to_string(n + 1) + " " + kind + (o.counted ? "" : " NOT COUNTED") + ": refill " + Num(o.refill_fraction) + " rounds " +
                           std::to_string(o.refill_rounds) + (o.melee_reload ? " reload" : "") + " heal " + Num(o.heal_fraction_queued) + " arrows " +
                           std::to_string(o.arrows) + " procs " + std::to_string(o.procs.size());
        for (const ItemGrant& g : side.items()) line += " item " + std::to_string(g.game_item) + "x" + std::to_string(g.count) + " " + g.source;
        side.with([&](RunController& run) {
            line += " speed " + Num(run.state().stats.move_speed + run.CharmStats().move_speed) + (run.Overcharged() ? " charged" : "") +
                    (run.BreaksGrabs(kill.now) ? " breaks" : "");
            HitContext hit;
            hit.now = kill.now + 0.2;
            hit.base_damage = 100;
            hit.target_hp = 60;
            hit.target_hp_max = 1000;
            hit.weapon_id = shotgun;
            hit.is_melee = false;
            line += " gun x" + Num(run.ComputeOutgoingMultiplier(hit).multiplier);
            if (n % 8 == 7 && run.state().character.build.overcharge.every > 0) line += run.UseOvercharge(kill.now + 0.3) ? " fires" : " no bolt";
            HealContext heal;
            heal.now = kill.now + 0.4;
            heal.amount = 100;
            heal.hp = 300;
            heal.hp_max = 1000;
            line += " heals " + Num(run.OnPlayerHealed(heal).amount);
            const auto special = run.Special(kill.now + 0.5);
            line += " special " + special.kind + " " + Num(special.cooldown_left) + (special.ready ? " ready" : "");
        });
        out.push_back(std::move(line));
    }
    return out;
}

constexpr int kKills = 19;  // fewer than a solo arena 1 has: the last kill pays with the clear

// The same player (character, outfit, perk) alone, as an online host and as its guest. What solo's script gave them, as text.
std::string SoloAgainstOnline(const std::shared_ptr<const Content>& content, const std::string& character, const SkinDef& skin,
                       const std::string& perk, int slot) {
    INFO(character << " / " << skin.id << " / " << (perk.empty() ? "no perk" : perk));
    OnlineSeatContext seat, partner;
    seat.unlocked_characters = {character, skin.id};
    if (skin.mod) seat.installed_mod_skins.insert(skin.id);
    if (!perk.empty()) {
        seat.unlocked_perks = {perk};
        seat.equipped[static_cast<std::size_t>(slot)] = perk;
    }
    partner.unlocked_characters = {"chris", "chris_bsaa"};
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    constexpr std::uint64_t kSeed = 4711;

    std::vector<std::string> solo;
    {
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        RunController run(content, Profile{}, options);
        REQUIRE(run.SetOnlineSeatContext(0, seat).ok());
        run.SetArenaPool({0}, 0);
        run.SetMapStage(0);
        REQUIRE(run.StartRun(character, kSeed, skin.id).ok());
        REQUIRE(run.BeginArena(1.0).ok());
        REQUIRE(run.DirectorActive());
        REQUIRE(run.state().arenas.back().budget > kKills);
        std::vector<std::string> live;
        double at = 2.0;
        Side side;
        side.with = [&](const std::function<void(RunController&)>& f) { f(run); };
        side.items = [&] { return run.ConsumeItemGrants(); };
        side.kill = [&](KillEvent kill) {
            for (int tries = 0; live.empty() && tries < 200; ++tries, at += 1.0) {
                for (const SpawnRequest& r : run.DirectorTick(at, std::vector<PlayerSpot>{spots[0]})) {
                    live.push_back("unit " + std::to_string(r.ticket));
                    run.DirectorSpawned(r.ticket, live.back());
                }
            }
            REQUIRE_FALSE(live.empty());
            kill.enemy_id = live.back();
            live.pop_back();
            return run.OnEnemyKilled(kill);
        };
        solo = Play(*content, side, kKills);
    }
    for (const int s : {0, 1}) {
        INFO((s == 0 ? "the host" : "the guest"));
        HostSession host(content, {}, Capabilities::All());
        REQUIRE(host.SetSeatContext(s, seat).ok());
        REQUIRE(host.SetSeatContext(1 - s, partner).ok());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        const Player me{character, skin.id}, chris{"chris", "chris_bsaa"};
        REQUIRE(host.Start(s == 0 ? me : chris, s == 0 ? chris : me, kSeed, 0, 1.0).ok());
        REQUIRE(host.SeatBuild(s));
        std::vector<std::uint64_t> live;
        double at = 2.0;
        Side side;
        side.with = [&](const std::function<void(RunController&)>& f) { REQUIRE(host.WithSeatRun(s, f)); };
        side.items = [&] { return host.TakeKillGrants(s); };
        side.kill = [&](KillEvent kill) {
            for (int tries = 0; live.empty() && tries < 200; ++tries, at += 1.0) {
                for (const SpawnRequest& r : host.Tick(at, spots)) {
                    live.push_back(r.ticket);
                    REQUIRE(host.Spawned(r.ticket));
                }
            }
            REQUIRE_FALSE(live.empty());
            const std::uint64_t ticket = live.back();
            live.pop_back();
            return host.Killed(ticket, s, kill);
        };
        CHECK(BuildWords(*host.SeatBuild(s)) == solo.front());
        const auto online = Play(*content, side, kKills);
        REQUIRE(online.size() == solo.size());
        for (std::size_t i = 0; i < solo.size(); ++i) CHECK(online[i] == solo[i]);
        CHECK(host.TakeKillGrants(1 - s).empty());
    }
    std::string text;
    for (const std::string& line : solo) text += line + "\n";
    return text;
}

const SkinDef* FirstSkin(const CharacterDef& ch) { return ch.skins.empty() ? nullptr : &ch.skins.front(); }

aw::Message Heartbeat() {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud.emplace();
    return m;
}

}  // namespace

TEST_CASE("every perk to equip gives online players what it gives in solo", "[online][online_traits][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    int played = 0;
    std::string given;
    for (const PerkDef& perk : loaded.content->perks()) {
        const int slot = perk.category == PerkCategory::Style ? 0 : perk.category == PerkCategory::Supply ? 1 : perk.category == PerkCategory::Support ? 2 : -1;
        if (slot < 0 || !perk.enabled || perk.run_only) continue;
        for (const CharacterDef& ch : loaded.content->characters()) {
            if (ch.tester_only || !ch.enabled || FirstSkin(ch) == nullptr) continue;
            if (!perk.characters.empty() && std::find(perk.characters.begin(), perk.characters.end(), ch.id) == perk.characters.end()) continue;
            given += SoloAgainstOnline(loaded.content, ch.id, *FirstSkin(ch), perk.id, slot);
            ++played;
            break;  // one of the characters it is for
        }
    }
    CHECK(played >= 40);
    // The script brought out what the perks give: a grenade, a flash grenade and a bomb a few kills, a refill, a broken grab.
    for (const char* sign : {" item 262x1 ", " item 264x1 ", " item 266x1 ", "refill 0.34", " breaks"}) {
        INFO(sign);
        CHECK(given.find(sign) != std::string::npos);
    }
}

// Piers's Overcharge fires on its button while the character skills are on; with them off (skills.json's switch) every ten kills
// charge the next gun hit, a bolt the host flies for either player.
TEST_CASE("Overcharge by kills charges and fires online as in solo", "[online][online_traits][online_run]") {
    ContentSources sources = ReadContentSources(test::ConfigDir());
    sources.skills.clear();
    const auto loaded = Content::LoadFromStrings(sources);
    REQUIRE(loaded.ok());
    const CharacterDef* piers = loaded.content->FindCharacter("piers");
    REQUIRE(piers != nullptr);
    const std::string given = SoloAgainstOnline(loaded.content, "piers", *FirstSkin(*piers), "piers_overcharge", 0);
    CHECK(given.find(" charged") != std::string::npos);
    CHECK(given.find(" fires") != std::string::npos);
}

TEST_CASE("every outfit gives online players what it gives in solo", "[online][online_traits][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    int played = 0;
    std::string given;
    for (const CharacterDef& ch : loaded.content->characters()) {
        if (ch.tester_only || !ch.enabled) continue;
        for (const SkinDef& skin : ch.skins) {
            given += SoloAgainstOnline(loaded.content, ch.id, skin, "", 0);
            ++played;
        }
    }
    CHECK(played >= 40);
    // Safari Chris's bomb, Mr. Death's chain, Classic Jill's crafted rounds, a refill, Krauser's arrows, Excella's stats.
    for (const char* sign : {" item 266x1 build", " chain", " charm:", "refill 0.", " arrows 1", " speed 0.0"}) {
        INFO(sign);
        CHECK(given.find(sign) != std::string::npos);
    }
}

// Clean Sweep and a stop's Clean Hands go by the hits their own player took (the user's pick), not the team's.
TEST_CASE("Clean Sweep online goes by the hits its own player took", "[online][online_traits][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const int owner = GENERATE(0, 1), hurt = GENERATE(0, 1);
    INFO("seat " << owner << " has the perk, seat " << hurt << " was hit");
    OnlineSeatContext seat, partner;
    partner.unlocked_characters = {"chris", "chris_bsaa", "sheva", "sheva_bsaa"};
    seat.unlocked_characters = {"chris", "chris_bsaa", "sheva", "sheva_bsaa"};
    seat.unlocked_perks = {"clean_sweep"};
    seat.equipped[2] = "clean_sweep";
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.SetSeatContext(owner, seat).ok());
    REQUIRE(host.SetSeatContext(1 - owner, partner).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 5, 0, 1.0).ok());
    host.ObserveHealth(0, 1000, 1000, 1.5);
    host.ObserveHealth(1, 1000, 1000, 1.5);
    host.ObserveHealth(hurt, 900, 1000, 2.0);
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    double now = 3.0;
    for (; !host.controller()->IsArenaComplete() && now < 2000.0; now += 1.0) {
        for (const SpawnRequest& r : host.Tick(now, spots)) {
            REQUIRE(host.Spawned(r.ticket));
            KillEvent kill;
            kill.now = now;
            kill.enemy_class = r.unit_class;
            kill.by_player = kill.grant_seat_effects = true;
            REQUIRE(host.Killed(r.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.controller()->IsArenaComplete());
    REQUIRE(host.FinishArena(now).ok());
    const auto& arena = host.controller()->state().arenas.back();
    CHECK(arena.seat_damage_taken[static_cast<std::size_t>(hurt)] > 0.0);
    CHECK(arena.seat_damage_taken[static_cast<std::size_t>(1 - hurt)] == 0.0);
    bool paid = false;
    for (const auto& [tx, amount] : host.controller()->state().supplies.transactions()) paid = paid || tx.find("clear:perk:clean_sweep") != std::string::npos;
    CHECK(paid == (hurt != owner));
}

// Claire's Harvardville: a guest's charge comes back sooner a kill on its own PC, as solo's.
TEST_CASE("a guest's shadow takes the build's refund off its special with the kills it hears of", "[online][online_traits]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto run = [&](bool shadow) {
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        RunController rc(loaded.content, Profile{}, options);
        OnlineSeatContext seat;
        seat.unlocked_characters = {"claire", "claire_degeneration"};
        const SkinDef* skin = FindSkin(*loaded.content->FindCharacter("claire"), "claire_degeneration");
        REQUIRE(skin != nullptr);
        if (skin->mod) seat.installed_mod_skins.insert(skin->id);
        REQUIRE(rc.SetOnlineSeatContext(0, seat).ok());
        rc.SetArenaPool({0}, 0);
        rc.SetMapStage(0);
        REQUIRE(rc.StartRun("claire", 1, "claire_degeneration").ok());
        REQUIRE(rc.state().character.build.special_refund_per_kill > 0.0);
        if (shadow) REQUIRE(rc.MirrorOnlineArena(1, true, 1.0).ok());
        else REQUIRE(rc.BeginArena(1.0).ok());
        REQUIRE(rc.UseSpecial(5.0).ok());
        rc.SpecialMoveOver(6.0, 0, false);
        const double before = rc.Special(10.0, 0).cooldown_left;
        REQUIRE(before > 0.0);
        if (shadow) {
            CHECK(rc.FeedSpecials(10.0, 3) == 3);
        } else {
            int killed = 0;
            for (double at = 2.0; killed < 3 && at < 200.0; at += 1.0) {
                for (const SpawnRequest& r : rc.DirectorTick(at, std::vector<PlayerSpot>{{0, {0, 0, 0}}})) {
                    if (killed == 3) break;
                    rc.DirectorSpawned(r.ticket, "u" + std::to_string(r.ticket));
                    KillEvent kill;
                    kill.now = 10.0;
                    kill.by_player = true;
                    kill.enemy_id = "u" + std::to_string(r.ticket);
                    REQUIRE(rc.OnEnemyKilled(kill).counted);
                    ++killed;
                }
            }
            REQUIRE(killed == 3);
        }
        return std::pair{before, rc.Special(10.0, 0).cooldown_left};
    };
    const auto solo = run(false), guest = run(true);
    CHECK(solo.second < solo.first);
    CHECK(guest.first == Catch::Approx(solo.first));
    CHECK(guest.second == Catch::Approx(solo.second));
}

TEST_CASE("the arena's last kill leaves its items for the clear's", "[online][online_traits][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    OnlineSeatContext seat;
    seat.unlocked_perks = {"chris_pocket_grenades"};
    seat.equipped[0] = "chris_pocket_grenades";  // a grenade every 4 kills
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.SetSeatContext(0, seat).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 5, 0, 1.0).ok());
    const int budget = host.controller()->state().arenas.back().budget;
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int kills = 0, given = 0;
    const int first = budget % 4;  // the partner's first ones: the last kill of all is a fourth of the host's
    for (double now = 3.0; !host.controller()->IsArenaComplete() && now < 2000.0; now += 1.0) {
        for (const SpawnRequest& r : host.Tick(now, spots)) {
            REQUIRE(host.Spawned(r.ticket));
            KillEvent kill;
            kill.now = now;
            kill.by_player = kill.grant_seat_effects = true;
            const auto o = host.Killed(r.ticket, kills++ < first ? 1 : 0, kill);
            REQUIRE(o.counted);
            const auto items = host.TakeKillGrants(0);
            for (const ItemGrant& g : items) given += g.count;
            const bool fourth = kills > first && (kills - first) % 4 == 0;
            CHECK(items.empty() == (!fourth || o.arena_complete));
            CHECK(host.TakeKillGrants(0).empty());  // each once
        }
    }
    REQUIRE(host.controller()->IsArenaComplete());
    CHECK(given == (budget - first) / 4 - 1);
    // The last one's: with the clear's own, for the reward's delivery.
    REQUIRE(host.FinishArena(3000.0).ok());
    const auto batch = host.PendingGrantsForSeat(0);
    REQUIRE(batch);
    int left = 0;
    for (const ItemGrant& g : batch->items) left += g.source == "chris_pocket_grenades" ? g.count : 0;
    CHECK(left == 1);
}

TEST_CASE("whose a death is and whether it is their kill", "[online][online_traits]") {
    // hit known: its player's, its thrower's; a barrel's is the last who hurt it, for the perks alone.
    CHECK(ot::CreditOf(true, 1, -1, -1, 0) == ot::Credit{1, true});
    CHECK(ot::CreditOf(true, -1, 1, 0, 0) == ot::Credit{1, true});
    CHECK(ot::CreditOf(true, -1, -1, -1, 0) == ot::Credit{0, false});
    CHECK(ot::CreditOf(true, -1, -1, -1, -1) == ot::Credit{-1, false});
    // no hit: who held it, then who hurt it.
    CHECK(ot::CreditOf(false, -1, -1, 1, 0) == ot::Credit{1, true});
    CHECK(ot::CreditOf(false, -1, -1, -1, 0) == ot::Credit{0, true});
    CHECK(ot::CreditOf(false, -1, -1, -1, -1) == ot::Credit{-1, false});
}

TEST_CASE("the guest gets each thing once, whatever heartbeats are lost or come twice", "[online][online_traits]") {
    ot::HostTotals host;
    host.At(77);
    ot::GuestHeard guest;
    const auto send = [&] { return guest.Hear(77, host.Wire(0.1, false)); };
    CHECK_FALSE(send().Any());  // nothing earned yet
    host.Item(0x0106, 1);
    auto news = send();
    REQUIRE(news.items.size() == 1);
    CHECK(news.items[0] == std::pair<std::uint16_t, int>{0x0106, 1});
    CHECK_FALSE(send().Any());  // the same heartbeat's counts again
    // Three heartbeats lost: all of it in the next one.
    host.Item(0x0106, 2);
    host.Refill();
    host.Item(0x0108, 1);
    host.Refill();
    host.Reload();
    host.Grab();
    host.Bolt(0x0212);
    (void)host.Wire(0.0, false);
    host.Bolt(0x0213);
    news = send();
    CHECK(news.items == std::vector<std::pair<std::uint16_t, int>>{{0x0108, 1}, {0x0106, 2}});
    CHECK(news.refills == 2);
    CHECK(news.reloads == 1);
    CHECK(news.grabs == 1);
    REQUIRE(news.bolt);
    CHECK(*news.bolt == 0x0213);
    CHECK_FALSE(send().Any());
    // More kinds than the block holds: the ones changed last go, an older one's total stays known.
    for (std::uint16_t item = 0x0201; item < 0x0209; ++item) host.Item(item, 1);
    const auto wire = host.Wire(0.0, false);
    CHECK(wire.count == np::ArenaTraits::kMax);
    CHECK(np::ValidTraits(wire));
    news = guest.Hear(77, wire);
    CHECK(news.items.size() == np::ArenaTraits::kMax);
    host.Item(0x0106, 1);
    news = send();
    CHECK(news.items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 1}});
    host.Item(0x0201, 1);  // one the block had no place for: with what it missed
    CHECK(send().items == std::vector<std::pair<std::uint16_t, int>>{{0x0201, 2}});
    // The counts wrap.
    for (int i = 0; i < 66000; ++i) host.Refill();
    (void)send();
    host.Refill();
    CHECK(send().refills == 1);
    for (int i = 0; i < 65535 - 467; ++i) {
        host.Refill();
        if (i % 20000 == 0) (void)send();
    }
    (void)send();
    REQUIRE(host.Wire(0.0, false).refills == 65535);
    host.Refill();
    host.Refill();
    CHECK(send().refills == 2);  // over the edge itself
    // A heartbeat from before, come late, says nothing, and the next one says no more than it brings.
    const auto late = host.Wire(0.0, false);
    host.Item(0x0106, 2);
    host.Grab();
    host.Bolt(0x0300);
    host.Refill();
    news = send();
    CHECK(news.items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 2}});
    CHECK(news.grabs == 1);
    CHECK(news.bolt);
    CHECK_FALSE(guest.Hear(77, late).Any());
    CHECK_FALSE(send().Any());
    host.Item(0x0106, 1);
    CHECK(send().items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 1}});
    // Another run, or a saved one going on, starts from nothing on both; the first heartbeat heard has all since then.
    host.At(78);
    CHECK(host.Wire(0.0, false).count == 0);
    CHECK(host.Wire(0.0, false).refills == 0);
    host.Item(0x0106, 1);
    host.Refill();
    news = guest.Hear(78, host.Wire(0.0, false));
    CHECK(news.items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 1}});
    CHECK(news.refills == 1);
    CHECK(news.grabs == 0);
    CHECK_FALSE(news.bolt);
    host.Item(0x0106, 1);
    CHECK(guest.Hear(78, host.Wire(0.0, false)).items.size() == 1);
    // Only one PC's game started again and the saved run went on: neither has counts of its own from before.
    for (const bool hostAgain : {true, false}) {
        INFO("the " << (hostAgain ? "host" : "guest") << "'s game started again");
        if (hostAgain) host = {};
        else guest = {};
        host.At(hostAgain ? 79 : 80);
        host.Item(0x0106, 1);
        host.Grab();
        news = guest.Hear(hostAgain ? 79 : 80, host.Wire(0.0, false));
        CHECK(news.items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 1}});
        CHECK(news.grabs == 1);
        CHECK(news.refills == 0);
        for (std::uint16_t item = 0x0201; item < 0x0209; ++item) host.Item(item, 1);
        (void)guest.Hear(hostAgain ? 79 : 80, host.Wire(0.0, false));
        host.Item(0x0106, 1);
        CHECK(guest.Hear(hostAgain ? 79 : 80, host.Wire(0.0, false)).items == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 1}});
    }
    host.At(78);
    host.Item(0x0106, 1);
    // Nothing that is no item.
    host.Item(0, 3);
    host.Item(0x10000, 3);
    host.Item(0x0107, 0);
    CHECK(host.Wire(0.0, false).count == 1);
}

TEST_CASE("the guest's speed on the wire is the host's word on it", "[online][online_traits]") {
    ot::HostTotals host;
    CHECK(host.Wire(0.0, false).moveSpeed == 1000);
    CHECK(host.Wire(0.125, false).moveSpeed == 1125);
    CHECK(host.Wire(-0.3, false).moveSpeed == 700);
    CHECK(host.Wire(50.0, true).moveSpeed == 4000);
    CHECK(host.Wire(-5.0, true).moveSpeed == 100);
    CHECK(host.Wire(std::nan(""), true).moveSpeed == 1000);
    CHECK(host.Wire(0.0, true).charged);
}

TEST_CASE("what has no room in the bag waits, and is given once", "[online][online_traits]") {
    ot::Owed owed;
    owed.Add(0x0106, 2);
    owed.Add(0x0201, 30);
    owed.Add(0x0106, 1);
    owed.Add(0, 5);
    owed.Add(0x0107, 0);
    CHECK(owed.items() == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 3}, {0x0201, 30}});
    int room = 1;
    owed.Deliver([&](std::uint16_t item, int n) { return item == 0x0106 ? std::min(room, n) : 0; });
    CHECK(owed.items() == std::vector<std::pair<std::uint16_t, int>>{{0x0106, 2}, {0x0201, 30}});
    owed.Deliver([&](std::uint16_t item, int n) { return item == 0x0106 ? n + 5 : n; });  // never less than nothing
    CHECK_FALSE(owed.Any());
    owed.Add(0x0202, 30);  // the scavenger's rounds wait for room: no more of them come meanwhile
    CHECK(owed.Holds(0x0202));
    CHECK_FALSE(owed.Holds(0x0201));
}

TEST_CASE("the guest's perks cross in the heartbeat's own block", "[online][online_traits]") {
    auto m = Heartbeat();
    np::ArenaTraits t;
    t.count = 2;
    t.items[0] = {0x0106, 3};
    t.items[1] = {0x0201, 65535};
    t.refills = 7;
    t.reloads = 300;
    t.grabs = 255;
    t.bolts = 1;
    t.boltEnemy = 0x0102;
    t.moveSpeed = 1130;
    t.charged = true;
    m.snapshot.hud->traits = t;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->traits);
    CHECK(*copy.snapshot.hud->traits == t);
    // None: none.
    m.snapshot.hud->traits.reset();
    REQUIRE(aw::Encode(m, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->traits);
    // Refused: an item twice, one past the count, none in the count, a speed out of its range, and a damaged block.
    const auto refused = [&](auto&& change) {
        auto bad = m;
        bad.snapshot.hud->traits = t;
        change(*bad.snapshot.hud->traits);
        aw::Packet out{};
        return !aw::Encode(bad, out);
    };
    CHECK(refused([](np::ArenaTraits& x) { x.items[1].item = x.items[0].item; }));
    CHECK(refused([](np::ArenaTraits& x) { x.items[2] = {0x0107, 1}; }));
    CHECK(refused([](np::ArenaTraits& x) { x.items[0] = {}; }));
    CHECK(refused([](np::ArenaTraits& x) { x.moveSpeed = 50; }));
    CHECK(refused([](np::ArenaTraits& x) { x.count = np::ArenaTraits::kMax + 1; }));
    // Damaged on its way: the block's every flag, its count, its spare bytes, an item twice, a speed out of range; and one said to
    // be none with something in it.
    m.snapshot.hud->traits = t;
    REQUIRE(aw::Encode(m, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    const auto damaged = [&](std::size_t at, std::uint8_t value) {
        aw::Packet bad = packet;
        REQUIRE(bad[aw::kTraitsAt + at] != value);
        bad[aw::kTraitsAt + at] = value;
        aw::Message out;
        return !aw::Decode(bad.data(), bad.size(), out);
    };
    CHECK(damaged(0, 0));
    CHECK(damaged(0, 2));
    CHECK(damaged(1, 1));
    CHECK(damaged(1, 3));
    CHECK(damaged(1, 200));
    CHECK(damaged(2, 2));
    CHECK(damaged(9, 0xFF));
    CHECK(damaged(11, 1));
    CHECK(damaged(14, 1));
    CHECK(damaged(15, 1));
    {
        aw::Packet bad = packet;
        for (const std::size_t i : {0u, 1u}) bad[aw::kTraitsAt + 20 + i] = bad[aw::kTraitsAt + 16 + i];  // both items the same
        aw::Message out;
        CHECK_FALSE(aw::Decode(bad.data(), bad.size(), out));
    }
}

TEST_CASE("a guest's flash grenade goes to the host as a use of its own, nothing else in it", "[online][online_traits][online_specials]") {
    os::Outbox out;
    out.Reset(9);
    auto* use = out.Open(os::Move::Flash);
    REQUIRE(use != nullptr);
    const os::Message message = out.Build(0);
    CHECK(os::Valid(message));
    const rmre5::online_inventory::Binding guest{1, 0, 11, 22, 9}, host{0, 1, 22, 11, 9};
    os::Packet packet{};
    REQUIRE(os::Encode(guest, message, packet));
    os::Message copy;
    REQUIRE(os::Decode(host, packet, copy));
    CHECK(copy == message);
    os::Inbox in;
    REQUIRE(in.Accept(copy));
    REQUIRE(in.Next() != nullptr);
    CHECK(in.Next()->move == os::Move::Flash);
    os::Action bad = message.actions[0];
    bad.count = 1;
    bad.hits[0] = {5, 10, -1};
    CHECK_FALSE(os::Valid(bad));
    bad = message.actions[0];
    bad.crits = 1;
    CHECK_FALSE(os::Valid(bad));
}

TEST_CASE("a thrown grenade hits by its thrower's build, solo's by the best of the players'", "[online][online_traits]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto of = [&](const char* perk) {
        const PerkDef* p = loaded.content->FindPerk(perk);
        REQUIRE(p != nullptr);
        REQUIRE(p->build);
        return *p->build;
    };
    using rmre5::throwntraits::Traits;
    Traits none;
    none.Add(SkinBuild{});
    CHECK_FALSE(none.Grenade());
    CHECK_FALSE(none.Mine());
    CHECK_FALSE(none.incendiaryBurns);
    Traits pouch;
    pouch.Add(of("supply_grenades"));
    CHECK(pouch.Grenade());
    CHECK(pouch.grenadeBonus > 0.0);
    Traits cluster;
    cluster.Add(of("josh_squad_tactics"));
    CHECK(cluster.bomblets == 4);
    CHECK(cluster.bombletRadius == Catch::Approx(250.0));
    CHECK(cluster.grenadeBonus == 0.0);  // the partner's Grenade Pouch is not his
    Traits fire;
    fire.Add(of("supply_incendiary"));
    CHECK(fire.incendiaryBurns);
    Traits both = pouch;
    both.Add(of("josh_squad_tactics"));
    CHECK(both.bomblets == 4);
    CHECK(both.grenadeBonus == pouch.grenadeBonus);
}
