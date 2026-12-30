// Online: the next batch (desk next-things-for-online, 2026-12-28): what solo's run still had that online left out. Ascension's
// bands online (BOW elites, Licker packs), each player's kept Cursed start curse online (the lobby's selection carries it, each
// PC keeps its own and lets it go at a cleared arena), the Nightmare at the run's last arena growing the run's Credits on both
// PCs, and more flash grenades where plagas are common.
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_check.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_selection_codec.h"
#include "rm/ascension.h"
#include "rm/content.h"
#include "rm/director.h"
#include "rm/profile.h"
#include "rm/stops.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
using rmre5::online_run::HostSession;
using nlohmann::json;

namespace {

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

Profile Open(const Content& content, int ascension) {
    Profile p;
    UnlockEverything(p, content);
    p.ascension.pick = ascension;
    return p;
}

std::string AscensionCurse(const RunController& rc) {
    for (const auto& c : rc.HeldCurses())
        if (c.source == "ascension") return c.id;
    return {};
}

// A seat as the adapter makes it (OnlineStartupSeatContext), its player's kept curse from their own PC's profile.
OnlineSeatContext Seat(const Profile& p, std::string kept) {
    OnlineSeatContext context;
    context.unlocked_characters = p.unlocked_characters;
    context.unlocked_perks = p.unlocked_perks;
    context.unlocked_weapons = p.unlocked_weapons;
    context.kept_curse = std::move(kept);
    return context;
}

// Each seat's Ascension curse of an online run at `level` (seed `seed`), the seats' kept curses `kept` ("": none; no context
// at all with `contexts` false).
std::array<std::string, 2> OnlineCurses(const Profile& host, std::uint64_t seed, std::array<std::string, 2> kept, bool contexts = true) {
    HostSession session(Shipped(), host, Capabilities::All());
    REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
    for (int seat = 0; contexts && seat < 2; ++seat)
        REQUIRE(session.SetSeatContext(seat, Seat(host, kept[static_cast<std::size_t>(seat)])).ok());
    const Status started = session.Start({"chris", ""}, {"sheva", ""}, seed, 0, 1.0);
    INFO(started.message);
    REQUIRE(started.ok());
    std::array<std::string, 2> out;
    for (int seat = 0; seat < 2; ++seat)
        REQUIRE(session.WithSeatRun(seat, [&](RunController& run) { out[static_cast<std::size_t>(seat)] = AscensionCurse(run); }));
    return out;
}

// An arena's earnings as the economy pays them: 10 kills, cleared at C (cut: ended by END THIS ARENA; wipe: none).
OnlineArenaEarnings Arena(const Content& content, bool cleared = true, bool cut = false) {
    const auto& eco = content.economy().credits;
    const double mult = content.routes().front().credit_mult;
    const double clear = cleared && !cut ? eco.per_arena_clear * eco.rating_mult[3] : 0.0;
    OnlineArenaEarnings a{10, 10, std::llround((eco.per_kill * 10.0 + clear) * mult), {}, false};
    if (cleared) a.rating = Rating::C;
    a.cut = cut;
    return a;
}

}  // namespace

TEST_CASE("Ascension 6+ online: the host's run plays the BOW elites and Licker packs as solo's", "[online][ascension][new_enemies]") {
    const auto content = Shipped();
    const auto& band = content->economy().ascension.bands.at(0);
    REQUIRE(band.from_level == 6);
    REQUIRE(band.packs.count("uEm32") == 1);
    const MapDef* facility = content->FindMapByStage(4);  // the Experimental Facility: its Lickers
    REQUIRE(facility != nullptr);
    const auto licker = std::find_if(facility->roster.begin(), facility->roster.end(), [](const MapEnemy& e) { return e.unit_class == "uEm32"; });
    REQUIRE(licker != facility->roster.end());
    REQUIRE(licker->special);
    for (const int level : {5, 6, 15}) {
        INFO("A" << level);
        HostSession host(content, Open(*content, level), Capabilities::All());
        REQUIRE(host.SetElites(true).ok());
        const Status started = host.Start({"chris", ""}, {"sheva", ""}, 41, 4, 1.0);
        INFO(started.message);
        REQUIRE(started.ok());
        REQUIRE(host.controller()->RunAscension() == level);
        const Director* director = host.controller()->director();
        REQUIRE(director != nullptr);
        const MapEnemy* lickers = nullptr;
        for (const MapEnemy& e : director->map().roster)
            if (e.unit_class == "uEm32" && e.home < 0) lickers = &e;
        REQUIRE(lickers != nullptr);
        if (level >= 6) {
            // Lickers, dogs and Bui Kichwa can be the elite; the Lickers come three at a time.
            CHECK(director->elite_specials() == StringSet(band.bow_elites.begin(), band.bow_elites.end()));
            CHECK(director->elite_specials().count("uEm32") == 1);
            CHECK(lickers->max_alive == std::max(licker->max_alive, band.packs.at("uEm32")));
        } else {
            CHECK(director->elite_specials().empty());
            CHECK(lickers->max_alive == licker->max_alive);
        }
    }
    // The band's classes are online classes: each on a map of the online routes (the host's more enemies), none offline-only, so
    // the adapter's allowlist (OnlineEnemyClasses) holds them and both PCs load them with their stage.
    std::set<std::string> banded(band.bow_elites.begin(), band.bow_elites.end());
    for (const auto& [cls, count] : band.packs) banded.insert(cls);
    for (const std::string& cls : banded) {
        INFO(cls);
        bool online = false;
        for (const int key : rmre5::online_maps::RoutePool(*content, true, true)) {
            const MapDef* map = content->FindMapByStage(key);
            if (map == nullptr || map->boss) continue;
            for (const MapEnemy& e : map->roster) online = online || (e.unit_class == cls && !e.offline && e.weight > 0.0);
        }
        CHECK(online);
    }
}

TEST_CASE("the lobby's selection carries each player's kept curse in its header's byte 44", "[online][online_selection][ascension]") {
    using namespace rmre5::online_selection;
    Selection s;
    s.character = "chris";
    s.skin = "chris_bsaa";
    s.catalogDigest[0] = 7;
    s.perkCount = 4;
    s.weaponCount = 2;
    s.keptCurse = 9;  // the stops' ninth curse
    const Binding guest{1, 0, 22, 11, 42};
    Sender sender(guest);
    REQUIRE(sender.Begin(s));
    Packet packet{};
    REQUIRE(Encode(*sender.Pending(), packet));
    CHECK(packet[44] == 9);
    Message got;
    REQUIRE(Decode(packet.data(), packet.size(), got));
    CHECK(got.selection.keptCurse == 9);
    CHECK(got.selection == s);
    // Bytes 45 and 46 stay reserved. The checkpoint owner in 47 is independent of the curse.
    Packet continued = packet;
    continued[47] = 3;
    REQUIRE(Decode(continued.data(), continued.size(), got));
    CHECK(got.selection.savedOwner == 3);
    CHECK(got.selection.keptCurse == 9);
    for (const std::size_t at : {std::size_t{45}, std::size_t{46}}) {
        Packet dirty = packet;
        dirty[at] = 1;
        CHECK_FALSE(Decode(dirty.data(), dirty.size(), got));
    }
    // An answer carries no selection, a kept curse neither.
    Selection none;
    CHECK(Empty(none));
    none.keptCurse = 1;
    CHECK_FALSE(Empty(none));
    Message ack{0, 1, Type::Accepted, 11, 22, 42, 1, {}};
    REQUIRE(Encode(ack, packet));
    packet[44] = 3;
    CHECK_FALSE(Decode(packet.data(), packet.size(), got));
}

TEST_CASE("online startup checks do not flag each seat's Ascension curse as an equipped perk", "[online][ascension][online_check]") {
    namespace check = rmre5::online_check;
    const auto content = Shipped();
    const auto profile = Open(*content, 11);
    const int players = GENERATE(2, 3, 4);
    HostSession host(content, profile, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    std::vector<rmre5::online_run::Player> guests;
    for (int seat = 0; seat < players; ++seat) {
        REQUIRE(host.SetSeatContext(seat, Seat(profile, seat % 2 ? "" : "curse_shaky_hands")).ok());
        if (seat) guests.push_back({"sheva", "sheva_bsaa"});
    }
    REQUIRE(host.StartGroup({"chris", "chris_bsaa"}, guests, 41, 0, 1.0).ok());
    for (int seat = 0; seat < players; ++seat) {
        CAPTURE(players, seat);
        auto want = check::WantOf(content, Seat(profile, ""), Capabilities::All(), seat ? "sheva" : "chris",
                                  seat ? "sheva_bsaa" : "chris_bsaa", 0);
        REQUIRE(want);
        REQUIRE(host.WithSeatRun(seat, [&](RunController& run) {
            REQUIRE_FALSE(AscensionCurse(run).empty());
            if (seat % 2 == 0) CHECK(AscensionCurse(run) == "curse_shaky_hands");
            check::Have have;
            have.perks = check::PlayedPerks(run, *want);
            CHECK(want->perks.count(AscensionCurse(run)) == 1);
            CHECK(check::Differences(*content, *want, have).empty());
            have.perks->insert("unexpected_perk");
            const auto issues = check::Differences(*content, *want, have);
            REQUIRE(issues.size() == 1);
            CHECK(issues.front().bad == "unexpected_perk");
        }));
    }
}

TEST_CASE("online Cursed start: each seat its own player's kept curse, the host's profile copy's never", "[online][ascension][curse_toll]") {
    const auto content = Shipped();
    // The run's online curses (the stops' that work between two machines): Frailty, Shaky Hands and a Dull Blades among them.
    for (const char* id : {"curse_frailty", "curse_shaky_hands", "curse_dull_smg"}) {
        INFO(id);
        REQUIRE(PerkWorksOnline(*content->FindPerk(id)));
    }
    Profile host = Open(*content, 11);  // A11: Cursed start
    REQUIRE(ResolveAscension(content->economy().ascension, 11).cursed_start);
    REQUIRE_FALSE(ResolveAscension(content->economy().ascension, 10).cursed_start);
    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        INFO("seed " << seed);
        // Each seat's own: the host's player's in seat 0, the guest's in seat 1.
        CHECK(OnlineCurses(host, seed, {"curse_shaky_hands", "curse_dull_smg"}) == std::array<std::string, 2>{"curse_shaky_hands", "curse_dull_smg"});
        CHECK(OnlineCurses(host, seed, {"", "curse_frailty"})[1] == "curse_frailty");
        // None kept, one that is no curse, one of no content: a drawn one, the same as with no kept curse at all.
        const auto drawn = OnlineCurses(host, seed, {"", ""});
        CHECK_FALSE(drawn[0].empty());
        CHECK_FALSE(drawn[1].empty());
        CHECK(OnlineCurses(host, seed, {"chris_veteran", "curse_of_old"}) == drawn);
        CHECK(OnlineCurses(host, seed, {}, false) == drawn);
        // The host's profile's kept curse (its own solo run's) is its PC's to send in the selection, not the run's to read.
        Profile kept = host;
        kept.ascension.kept_curse = {"curse_shaky_hands", "curse_frailty"};
        CHECK(OnlineCurses(kept, seed, {"", ""}) == drawn);
        CHECK(OnlineCurses(kept, seed, {}, false) == drawn);
    }
    // A10 has no Cursed start: no curse, whatever is kept.
    CHECK(OnlineCurses(Open(*content, 10), 3, {"curse_shaky_hands", "curse_dull_smg"}) == std::array<std::string, 2>{"", ""});
}

TEST_CASE("each PC keeps its own player's online Cursed start curse until an arena is cleared", "[online][ascension][persistence]") {
    const auto content = Shipped();
    test::TempDir dir("online-kept-curse");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 2812;

    SECTION("kept and saved; a next solo run at A11 gives it again") {
        test::Harness h(content, Open(*content, 11), Capabilities::All(), &store);
        REQUIRE(h.rc.KeepOnlineCurse("curse_dull_smg").ok());
        CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{"curse_dull_smg"});
        CHECK(store.Load().profile.ascension.kept_curse == std::vector<std::string>{"curse_dull_smg"});
        REQUIRE(h.rc.KeepOnlineCurse("curse_dull_smg").ok());  // the same again changes nothing
        // Not one of the stops' curses: refused, nothing changes.
        CHECK(h.rc.KeepOnlineCurse("curse_of_old").code == ErrorCode::UnknownId);
        CHECK(h.rc.KeepOnlineCurse("chris_veteran").code == ErrorCode::UnknownId);
        CHECK(h.rc.KeepOnlineCurse("").code == ErrorCode::UnknownId);
        CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{"curse_dull_smg"});
        test::Harness next(content, store.Load().profile);
        REQUIRE(next.rc.StartRun("chris", 77).ok());
        CHECK(AscensionCurse(next.rc) == "curse_dull_smg");
    }
    SECTION("a split-screen partner's kept curse stays beside it") {
        Profile p = Open(*content, 11);
        p.ascension.kept_curse = {"", "curse_shaky_hands"};
        test::Harness h(content, p, Capabilities::All(), &store);
        REQUIRE(h.rc.KeepOnlineCurse("curse_frailty").ok());
        CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{"curse_frailty", "curse_shaky_hands"});
    }
    SECTION("a cleared arena of a Cursed start run lets it go; a split-screen partner's stays") {
        Profile p = Open(*content, 11);
        p.ascension.kept_curse = {"curse_frailty", "curse_shaky_hands"};
        test::Harness h(content, p, Capabilities::All(), &store);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Arena(*content), false, 11).ok());
        CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{"", "curse_shaky_hands"});
        CHECK(store.Load().profile.ascension.kept_curse == std::vector<std::string>{"", "curse_shaky_hands"});
    }
    SECTION("alone: nothing left") {
        Profile p = Open(*content, 11);
        p.ascension.kept_curse = {"curse_frailty"};
        test::Harness h(content, p, Capabilities::All(), &store);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Arena(*content), false, 15).ok());
        CHECK(h.rc.profile().ascension.kept_curse.empty());
    }
    SECTION("a wipe, an arena cut short or a run with no Cursed start keeps it") {
        const auto keeps = [&](const OnlineArenaEarnings& award, int level) {
            Profile p = Open(*content, 11);
            p.ascension.kept_curse = {"curse_frailty"};
            test::Harness h(content, p, Capabilities::All(), &store);
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, award, false, level).ok());
            return h.rc.profile().ascension.kept_curse == std::vector<std::string>{"curse_frailty"};
        };
        CHECK(keeps(Arena(*content, false), 11));
        CHECK(keeps(Arena(*content, true, true), 11));
        CHECK(keeps(Arena(*content), 10));
        CHECK(keeps(Arena(*content), 0));
    }
}

TEST_CASE("a Nightmare beaten at an online run's last arena grows the run's Credits on each PC", "[online][nightmare][persistence]") {
    const auto content = Shipped();
    const auto& eco = content->economy();
    const double mult = eco.nightmare.pay.last_credits_mult;
    REQUIRE(mult == 1.5);
    REQUIRE(eco.ladder.lengths.front().arenas == 4);
    const OnlineArenaEarnings plain = Arena(*content);
    // `nightmareAt`: the arena whose boss was beaten as a Nightmare (0 none); `boss`: the last arena's boss beaten as it is.
    const auto bank = [&](int nightmareAt, bool completed, bool boss = true) {
        test::TempDir dir("online-nightmare-pay");
        ProfileStore store(dir.path() / "profile.json");
        test::Harness h(content, {}, Capabilities::All(), &store);
        for (int arena = 1; arena <= 4; ++arena) {
            OnlineArenaEarnings a = plain;
            if (arena == 4 && boss) a.boss = 103;
            if (arena == nightmareAt) {
                a.boss = 103;
                a.nightmare = true;
            }
            REQUIRE(h.rc.RecordOnlineEarnings(7, "chris", arena, a).ok());
        }
        const auto banked = h.rc.BankOnlineEarnings(7, completed);
        INFO(banked.status().message);
        REQUIRE(banked.ok());
        CHECK(store.Load().profile.credits.balance() == banked->credits_banked);
        return *banked;
    };
    const std::int64_t run = 4 * plain.credits;
    const RunSummary nightmare = bank(4, true);
    CHECK(nightmare.nightmare_credits == std::llround(static_cast<double>(run) * (mult - 1.0)));
    CHECK(nightmare.nightmare_credits > 0);
    CHECK(nightmare.credits_banked == run + nightmare.nightmare_credits + eco.credits.run_complete_bonus);
    // Its boss as it is, a Nightmare at an arena before the last, or a run that stopped: the arenas' own Credits.
    for (const auto& [at, completed] : {std::pair{0, true}, std::pair{2, true}, std::pair{4, false}}) {
        INFO("Nightmare at " << at << (completed ? ", won" : ", stopped"));
        const RunSummary other = bank(at, completed);
        CHECK(other.nightmare_credits == 0);
        if (completed) CHECK(other.credits_banked == run + eco.credits.run_complete_bonus);
    }
}

// The shop draws its items with the same offer context (MakeOfferContext): only the chests are played here.
TEST_CASE("online chests favour flash grenades where plagas are common, as solo's", "[online][online_chest][new_enemies]") {
    // Chests that always hold an item, no keys, no refines: the favoured item drawn 20 times as often as each other.
    const auto chests = [](int fromLevel) {
        std::vector<std::string> errors;
        ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
        REQUIRE(errors.empty());
        json eco = json::parse(src.economy);
        eco["keys"]["enabled"] = false;
        eco["chests"]["weapon_chance"] = 0.0;
        eco["chests"]["item_chance"] = 1.0;
        eco["refine"]["chest_chance"] = 0.0;
        eco["flash_grenades"]["from_level"] = fromLevel;
        eco["flash_grenades"]["weight_mult"] = 20.0;  // the loader's most
        src.economy = eco.dump();
        const ContentLoadResult r = Content::LoadFromStrings(src);
        for (const std::string& e : r.errors) UNSCOPED_INFO(e);
        REQUIRE(r.ok());
        return r.content;
    };
    const EquipmentDef* flash = Shipped()->loadouts().FindEquipment("flash_grenade");
    REQUIRE(flash != nullptr);
    const auto flashes = [&](const std::shared_ptr<const Content>& content) {
        int got = 0, opened = 0;
        for (std::uint64_t seed = 1; seed <= 40; ++seed) {
            HostSession host(content, {}, Capabilities::All());
            REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
            REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, seed, 0, 1.0).ok());
            REQUIRE(host.controller()->ArenaThreatLevel() >= 1);
            const auto sites = host.ChestSites();
            REQUIRE(sites != 0);
            unsigned site = 0;
            while (!(sites & (UINT64_C(1) << site))) ++site;
            const auto loot = host.OpenChestSite(static_cast<int>(seed % 2), site, 2.0);
            REQUIRE(loot.outcome == rmre5::online_chest::Outcome::Opened);
            if (loot.count == 0) continue;
            ++opened;
            got += loot.item == flash->game_item ? 1 : 0;
        }
        REQUIRE(opened >= 20);
        return static_cast<double>(got) / opened;
    };
    const double favoured = flashes(chests(1)), plain = flashes(chests(0));  // from the first threat level; never (0)
    CHECK(favoured > 0.5);
    CHECK(plain < 0.25);
    CHECK(favoured > 3.0 * plain);
}
