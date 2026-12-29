// DAILY FOR TWO (2026-12-20, desk online-2: the Online: Next Moves workshop's o-daily, "later", and D1 "pair": "The day
// also draws a second character and outfit for the partner seat (never the same one). Each of you wears yours and plays
// the day's perks for them." and "A co-op daily gets its own board and its own try, apart from your solo one."): the
// partner seat's draw, the online run started as the day's co-op daily, each PC's own try and record, the checkpoint and
// the profile file keeping the day.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_run_session.h"
#include "rm/daily.h"
#include "rm/profile.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;

namespace {

const std::vector<int> kDuoStages{0, 1, 5, 6, 7};

std::string Day(std::int64_t n) { return DailyDate(1796042096 + n * 86400); }

// The solo perks as PlanDaily drew them before DAILY FOR TWO (its loop, copied): the refactor into DrawPerks must draw the
// same, or every player's day would change.
std::vector<std::string> SoloPerksAsBefore(const Content& content, const DailyPlan& plan) {
    std::vector<std::string> out;
    const CharacterDef* who = content.FindCharacter(plan.character_id);
    if (who == nullptr) return out;
    Rng perks = Rng::Derive(plan.seed, streams::kDailyPerks);
    for (const PerkCategory slot : {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support}) {
        std::vector<const PerkDef*> choices;
        for (const PerkDef& p : content.perks()) {
            if (!p.enabled || p.run_only || p.category != slot || p.id == who->starting_passive) continue;
            if (!p.characters.empty() && std::find(p.characters.begin(), p.characters.end(), plan.character_id) == p.characters.end()) continue;
            const bool clash = std::any_of(out.begin(), out.end(), [&](const std::string& taken) {
                return std::find(p.exclusive_with.begin(), p.exclusive_with.end(), taken) != p.exclusive_with.end();
            });
            if (!clash) choices.push_back(&p);
        }
        if (!choices.empty()) out.push_back(choices[perks.Index(choices.size())]->id);
    }
    return out;
}

// A cleared arena's award at a C, as the economy pays it for 10 kills of 10.
OnlineArenaEarnings ClearAward(const Content& content, std::int64_t score) {
    const auto& economy = content.economy().credits;
    const auto credits = std::llround((economy.per_kill * 10.0 + economy.per_arena_clear * economy.rating_mult[3]) *
                                      content.routes().front().credit_mult);
    OnlineArenaEarnings a{10, 10, credits, Rating::C, false};
    a.score = score;
    return a;
}

// The partner as PlanDaily drew it before the mods' outfits came in (2026-12-27; its loop, copied: the game's own outfits, no
// costume slot rule): every day before mods_from must draw this, or a past day's pair would change.
std::pair<std::string, std::string> PartnerAsBefore(const Content& content, const DailyPlan& plan) {
    const auto& daily = content.economy().daily;
    std::vector<std::pair<const CharacterDef*, std::vector<const SkinDef*>>> pool;
    for (const CharacterDef& c : content.characters()) {
        if (!c.enabled || c.tester_only || daily.exclude.count(c.id) != 0 || c.id == plan.character_id) continue;
        std::vector<const SkinDef*> skins;
        for (const SkinDef& s : c.skins) {
            if (!s.mod && daily.exclude.count(s.id) == 0) skins.push_back(&s);
        }
        if (!skins.empty()) pool.emplace_back(&c, std::move(skins));
    }
    if (pool.empty()) return {};
    Rng pick = Rng::Derive(plan.seed, streams::kDailyPartner);
    const auto& partner = pool[pick.Index(pool.size())];
    return {partner.first->id, partner.second[pick.Index(partner.second.size())]->id};
}

}  // namespace

TEST_CASE("DAILY FOR TWO: the days before mods_from draw the pair they drew before", "[daily][daily-two]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const Content& content = *loaded.content;
    REQUIRE_FALSE(content.economy().daily.mods_from.empty());
    int before = 0;
    for (std::int64_t n = 0; n < 400; ++n) {
        const std::string date = Day(n);
        if (DailyDrawsMods(content, date)) continue;
        INFO(date);
        ++before;
        const DailyPlan plan = PlanDaily(content, date);
        const auto [character, skin] = PartnerAsBefore(content, plan);
        CHECK(plan.partner_character_id == character);
        CHECK(plan.partner_skin_id == skin);
    }
    CHECK(before > 20);  // 30 NOV 2026 to the day before mods_from
    // Why the slot rule left those days alone: the game's own outfits never share a costume slot.
    std::map<std::int64_t, std::string> slots;
    for (const CharacterDef& c : content.characters()) {
        if (!c.enabled || c.tester_only || content.economy().daily.exclude.count(c.id) != 0) continue;
        for (const SkinDef& s : c.skins) {
            if (s.mod) continue;
            const std::int64_t slot = s.costume_index >= 0 ? s.costume_index : c.costume_index;
            const auto [at, fresh] = slots.emplace(slot, s.id);
            INFO(s.id << " shares slot " << slot << " with " << at->second);
            CHECK(fresh);
        }
    }
}

TEST_CASE("DAILY FOR TWO: the day draws a partner seat, never its own character, on dice of its own", "[daily][daily-two]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const Content& content = *loaded.content;
    const std::vector<PerkCategory> slots = {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support};
    std::set<std::string> partners, firsts;
    for (std::int64_t n = 0; n < 200; ++n) {
        const std::string date = Day(n);
        INFO(date);
        const DailyPlan plan = PlanDaily(content, date);
        REQUIRE(plan.has_partner());
        CHECK(PlanDaily(content, date).partner_character_id == plan.partner_character_id);  // the same on every machine
        CHECK(PlanDaily(content, date).partner_skin_id == plan.partner_skin_id);
        CHECK(PlanDaily(content, date).partner_perks == plan.partner_perks);
        // The solo daily as it was: the day's own perks drawn as before.
        CHECK(plan.perks == SoloPerksAsBefore(content, plan));
        // Never the day's character; one of the game's own outfits of the partner's, never excluded.
        CHECK(plan.partner_character_id != plan.character_id);
        const CharacterDef* partner = content.FindCharacter(plan.partner_character_id);
        REQUIRE(partner != nullptr);
        CHECK(partner->enabled);
        CHECK_FALSE(partner->tester_only);
        CHECK(content.economy().daily.exclude.count(partner->id) == 0);
        const SkinDef* skin = FindSkin(*partner, plan.partner_skin_id);
        REQUIRE(skin != nullptr);
        CHECK((!skin->mod || DailyDrawsMods(content, date)));  // a mod's outfit only from mods_from on
        // Two seats never share a costume slot (the online lobby tells the two players apart by it).
        const CharacterDef* own = content.FindCharacter(plan.character_id);
        REQUIRE(own != nullptr);
        const SkinDef* ownSkin = FindSkin(*own, plan.skin_id);
        REQUIRE(ownSkin != nullptr);
        const std::int64_t a = ownSkin->costume_index >= 0 ? ownSkin->costume_index : own->costume_index;
        const std::int64_t b = skin->costume_index >= 0 ? skin->costume_index : partner->costume_index;
        CHECK(a != b);
        // The partner's perks: one a slot, for the partner's character.
        REQUIRE(plan.partner_perks.size() == slots.size());
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const PerkDef* p = content.FindPerk(plan.partner_perks[i]);
            REQUIRE(p != nullptr);
            CHECK(p->category == slots[i]);
            CHECK(p->id != partner->starting_passive);
            CHECK((p->characters.empty() ||
                   std::find(p->characters.begin(), p->characters.end(), partner->id) != p->characters.end()));
        }
        // The online run's first map: one of the pool, the same on both PCs.
        const int first = DailyFirstStage(plan, kDuoStages);
        CHECK(std::find(kDuoStages.begin(), kDuoStages.end(), first) != kDuoStages.end());
        CHECK(DailyFirstStage(plan, kDuoStages) == first);
        partners.insert(plan.partner_character_id);
        firsts.insert(std::to_string(first));
    }
    CHECK(partners.size() > 4);  // the days vary
    CHECK(firsts.size() > 2);
    CHECK(DailyFirstStage(PlanDaily(content, Day(0)), {}) == -1);
    CHECK(DailyFirstStage(DailyPlan{}, kDuoStages) == -1);
}

TEST_CASE("DAILY FOR TWO: an online run starts as the day's co-op daily with the day's pair, seed, length and perks",
          "[daily][daily-two][online]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = loaded.content;
    const std::string date = Day(GENERATE(0, 3, 11));
    INFO(date);
    const DailyPlan plan = PlanDaily(*content, date);
    REQUIRE(plan.has_partner());
    const Player host{plan.character_id, plan.skin_id}, guest{plan.partner_character_id, plan.partner_skin_id};
    // The day's first map is drawn from any map an online run may start on (2026-12-28, desk next-things-for-online's p-daily:
    // "from any first arena", as solo's daily; the five Duo stages before), whatever the host's settings, as the host's menu
    // draws it; the session's own pool is the route pool, campaign areas too (the second read: two pools gave two maps).
    const std::vector<int> starts = rmre5::online_maps::DailyPool(*content);
    const std::vector<int> routes = rmre5::online_maps::RoutePool(*content, true, true);
    REQUIRE(starts.size() > rmre5::online_maps::ArenaPool(*content).size());
    CHECK(starts == rmre5::online_maps::HostArenas(*content, true, true));
    CHECK(std::find(starts.begin(), starts.end(), 113) == starts.end());  // The Port stays offline
    const int stage = DailyFirstStage(plan, starts);
    REQUIRE(stage >= 0);
    Profile mine;
    mine.ascension.open = 3;  // a level picked for normal runs: a daily has none
    {
        HostSession session(content, mine, Capabilities::All());
        REQUIRE(session.SetArenaPool(routes).ok());
        REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(session.SetDaily(date).ok());
        CHECK(session.Daily() == date);
        REQUIRE(session.Start(host, guest, 108, stage, 1, "short").ok());  // the host's seed and length give way to the day's
        const RunState& st = session.controller()->state();
        CHECK(st.daily_date == date);
        CHECK(st.seed == plan.seed);
        CHECK(st.length_id == plan.length_id);
        CHECK(st.ascension == 0);
        CHECK(session.controller()->CoopDailyRun());
        const auto one = session.SeatPlayer(0), two = session.SeatPlayer(1);
        REQUIRE(one);
        REQUIRE(two);
        CHECK(one->character == plan.character_id);
        CHECK(two->character == plan.partner_character_id);
        CHECK(two->skin == plan.partner_skin_id);
        // Each seat plays the day's perks for it.
        for (int seat = 0; seat < 2; ++seat) {
            const auto& perks = seat == 0 ? plan.perks : plan.partner_perks;
            REQUIRE(session.WithSeatRun(seat, [&](RunController& run) {
                for (const std::string& id : perks) CHECK(run.state().perks.count(id) == 1);
            }));
        }
    }
    // Refused: the players not the day's pair (swapped, or another outfit), another first map, START AT, a bad day.
    const auto refused = [&](const Player& a, const Player& b, int on) {
        HostSession session(content, mine, Capabilities::All());
        REQUIRE(session.SetArenaPool(routes).ok());
        REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(session.SetDaily(date).ok());
        return !session.Start(a, b, 108, on, 1).ok();
    };
    CHECK(refused(guest, host, stage));
    CHECK(refused(host, Player{guest.character, "not-its-outfit"}, stage));
    const int other = stage == starts.front() ? starts.back() : starts.front();
    CHECK(refused(host, guest, other));
    int others = 0;
    for (const int on : starts) {  // another map of the pool is not the day's
        if (on != stage && others++ < 6) CHECK(refused(host, guest, on));
    }
    HostSession bad(content, mine, Capabilities::All());
    CHECK_FALSE(bad.SetDaily("2026-02-30").ok());
    CHECK(bad.SetDaily("").ok());
    CHECK(bad.Daily().empty());
    // Without the day the day's pair is two players like any: a character this profile has not opened is refused again.
    {
        RunController probe(content, mine);
        bool locked = false;
        for (const auto& c : probe.Characters()) {
            if (c.id == plan.character_id || c.id == plan.partner_character_id) locked = locked || c.gate != CharacterGate::Selectable;
        }
        HostSession plain(content, mine, Capabilities::All());
        REQUIRE(plain.SetArenaPool(routes).ok());
        REQUIRE(plain.AllowOnlyClasses({"uEm10"}).ok());
        const auto lent = plain.Start(host, guest, 108, stage, 1);
        INFO(lent.message);
        CHECK(lent.ok() == !locked);
    }
    // Without the day a run is a normal one: the starting two play it.
    HostSession normal(content, mine, Capabilities::All());
    REQUIRE(normal.SetArenaPool(routes).ok());
    REQUIRE(normal.AllowOnlyClasses({"uEm10"}).ok());
    const auto normalStart = normal.Start(Player{"chris", "chris_bsaa"}, Player{"sheva", "sheva_bsaa"}, 108, stage, 1);
    INFO(normalStart.message);
    REQUIRE(normalStart.ok());
    CHECK(normal.controller()->state().daily_date.empty());
    CHECK(normal.controller()->state().seed == 108);
}

TEST_CASE("DAILY FOR TWO with three and four: seats 2 and 3 play the day's two characters again, with their perks",
          "[daily][daily-two][online][coop]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = loaded.content;
    const std::string date = Day(GENERATE(0, 3));
    INFO(date);
    const DailyPlan plan = PlanDaily(*content, date);
    REQUIRE(plan.has_partner());
    const Player own{plan.character_id, plan.skin_id}, partner{plan.partner_character_id, plan.partner_skin_id};
    const std::vector<int> starts = rmre5::online_maps::DailyPool(*content);
    const std::vector<int> routes = rmre5::online_maps::RoutePool(*content, true, true);
    const int stage = DailyFirstStage(plan, starts);
    REQUIRE(stage >= 0);
    const auto start = [&](const std::vector<Player>& guests) {
        auto session = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
        REQUIRE(session->SetArenaPool(routes).ok());
        REQUIRE(session->AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(session->SetDaily(date).ok());
        const auto status = session->StartGroup(own, guests, 108, stage, 1);
        INFO(status.message);
        return status.ok() ? std::move(session) : nullptr;
    };
    for (const auto& guests : {std::vector<Player>{partner, own}, std::vector<Player>{partner, own, partner}}) {
        const auto session = start(guests);
        REQUIRE(session);
        CHECK(session->Seats() == 1 + static_cast<int>(guests.size()));
        CHECK(session->controller()->SeatCount() == session->Seats());
        for (int seat = 0; seat < session->Seats(); ++seat) {
            const auto player = session->SeatPlayer(seat);
            REQUIRE(player);
            CHECK(player->character == (seat % 2 ? plan.partner_character_id : plan.character_id));
            const auto& perks = seat % 2 ? plan.partner_perks : plan.perks;
            REQUIRE(session->WithSeatRun(seat, [&](RunController& run) {
                for (const std::string& id : perks) CHECK(run.state().perks.count(id) == 1);
            }));
        }
    }
    // Refused: a third seat that is not the day's character, a fourth that is not the partner, a fifth player.
    CHECK_FALSE(start({partner, partner}));
    CHECK_FALSE(start({partner, own, own}));
    CHECK_FALSE(start({partner, own, partner, own}));
    // Each PC counts its own try: seat 2 the day's character, 3 the partner's.
    test::TempDir dir("daily-four-try");
    ProfileStore store(dir.path() / "profile.json");
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.CountCoopDaily(date, 2).ok());
    }
    REQUIRE(store.Load().profile.CoopDailyFor(date) != nullptr);
    CHECK(store.Load().profile.CoopDailyFor(date)->character_id == plan.character_id);
}

TEST_CASE("DAILY FOR TWO: only an online run plays a daily with a second seat", "[daily][daily-two]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string date = Day(5);
    const DailyPlan plan = PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    test::Harness h(loaded.content, {}, Capabilities::All());
    CHECK_FALSE(h.rc.StartCoopDailyRun(date).ok());  // not an online run's controller
    REQUIRE(h.rc.StartDailyRun(date).ok());
    CHECK_FALSE(h.rc.AddSeat(plan.partner_character_id, plan.partner_skin_id).ok());  // a solo daily stays solo
    CHECK_FALSE(h.rc.CoopDailyRun());
}

TEST_CASE("DAILY FOR TWO: each PC counts its own co-op try, apart from its solo daily", "[daily][daily-two][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string date = Day(7);
    const DailyPlan plan = PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    test::TempDir dir("daily-two-try");
    ProfileStore store(dir.path() / "profile.json");
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.CoopDailyOpen(date));
        CHECK_FALSE(h.rc.CountCoopDaily(date, 4).ok());  // seats 0 to 3 (a group of four since 2026-12-29)
        CHECK_FALSE(h.rc.CountCoopDaily(date, -1).ok());
        REQUIRE(h.rc.CountCoopDaily(date, 1).ok());  // the guest: the partner's seat
        // Its first arena not over yet: a fault there gives the try back (desk online-3), counted once all the same.
        CHECK(h.rc.CoopDailyOpen(date));
        REQUIRE(h.rc.CountCoopDaily(date, 1).ok());
        CHECK(h.rc.profile().CoopDailyFor(date)->attempts == 1);
        REQUIRE(store.Load().profile.CoopDailyFor(date) != nullptr);
        CHECK(store.Load().profile.CoopDailyFor(date)->open);  // a crash in arena 1 keeps it open too
        // Left by choice: used.
        REQUIRE(h.rc.SpendCoopDaily(Day(8)).ok());  // another day's: nothing
        CHECK(h.rc.CoopDailyOpen(date));
        REQUIRE(h.rc.SpendCoopDaily(date).ok());
        CHECK_FALSE(h.rc.CoopDailyOpen(date));
        CHECK_FALSE(h.rc.CountCoopDaily(date, 1).ok());  // once a day
        CHECK(h.rc.DailyOpen(date));                       // the solo daily's try is its own
        CHECK(h.rc.CoopDailyOpen(Day(8)));                  // and the next day is open
    }
    const auto reloaded = store.Load();
    REQUIRE(reloaded.errors.empty());
    const DailyRecord* record = reloaded.profile.CoopDailyFor(date);
    REQUIRE(record != nullptr);
    CHECK(record->attempts == 1);
    CHECK(record->character_id == plan.partner_character_id);
    CHECK(record->skin_id == plan.partner_skin_id);
    CHECK(record->length_id == plan.length_id);
    CHECK_FALSE(record->finished);
    CHECK_FALSE(record->open);
    CHECK(reloaded.profile.DailyFor(date) == nullptr);
}

TEST_CASE("DAILY FOR TWO: the try is used once its first arena is over, cleared or wiped", "[daily][daily-two][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string date = Day(12);
    const DailyPlan plan = PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    for (const bool cleared : {true, false}) {
        INFO("cleared " << cleared);
        test::Harness h(loaded.content, {}, Capabilities::All());
        REQUIRE(h.rc.CountCoopDaily(date, 0).ok());
        CHECK(h.rc.CoopDailyOpen(date));
        const OnlineArenaEarnings award = cleared ? ClearAward(*loaded.content, 500) : OnlineArenaEarnings{10, 0, 0, {}, false};
        REQUIRE(h.rc.RecordOnlineEarnings(901, plan.character_id, 1, award, false, 0, date).ok());
        CHECK_FALSE(h.rc.CoopDailyOpen(date));
        CHECK(h.rc.profile().CoopDailyFor(date)->attempts == 1);
    }
}

TEST_CASE("DAILY FOR TWO: the online checkpoint keeps the day; banked, the co-op record takes the arenas' scores",
          "[daily][daily-two][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string date = Day(9);
    const DailyPlan plan = PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    test::TempDir dir("daily-two-bank");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 7171;
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.CountCoopDaily(date, 0).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, plan.character_id, 1, ClearAward(*loaded.content, 12000), false, 3, date).ok());
        // The same run with another day, or none, is another run's.
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, plan.character_id, 2, ClearAward(*loaded.content, 9000), false, 0, Day(10)).ok());
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, plan.character_id, 2, ClearAward(*loaded.content, 9000)).ok());
        OnlineArenaEarnings forged = ClearAward(*loaded.content, -5);
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, plan.character_id, 2, forged, false, 0, date).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, plan.character_id, 2, ClearAward(*loaded.content, 9000), false, 0, date).ok());
    }
    const auto reloaded = store.Load();
    REQUIRE(reloaded.errors.empty());
    REQUIRE(reloaded.profile.online_run);
    CHECK(reloaded.profile.online_run->daily_date == date);
    CHECK(reloaded.profile.online_run->ascension == 0);  // a daily has no level, whatever the host's pick
    REQUIRE(reloaded.profile.online_run->arenas.size() == 2);
    CHECK(reloaded.profile.online_run->arenas[0].score == 12000);
    CHECK(reloaded.profile.online_run->arenas[1].score == 9000);
    test::Harness h(loaded.content, reloaded.profile, Capabilities::All(), &store);
    const auto summary = h.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(summary.ok());
    CHECK(summary->daily_date == date);
    CHECK(summary->daily_score == 21000);
    const DailyRecord* record = h.rc.profile().CoopDailyFor(date);
    REQUIRE(record != nullptr);
    CHECK(record->finished);
    CHECK(record->score == 21000);
    CHECK(record->attempts == 1);
    CHECK(record->arenas_cleared == 2);
    CHECK(record->character_id == plan.character_id);
    REQUIRE(h.rc.profile().coop_daily_best);
    CHECK(h.rc.profile().coop_daily_best->score == 21000);
    CHECK(h.rc.profile().DailyFor(date) == nullptr);  // the solo daily's record untouched
    CHECK_FALSE(h.rc.profile().daily_best);
    // Kept in the profile file.
    const auto again = store.Load();
    REQUIRE(again.errors.empty());
    REQUIRE(again.profile.CoopDailyFor(date) != nullptr);
    CHECK(again.profile.CoopDailyFor(date)->score == 21000);
    REQUIRE(again.profile.coop_daily_best);
    CHECK(again.profile.coop_daily_best->date == date);
}

TEST_CASE("DAILY FOR TWO: a co-op daily's boss opens the ladder only as a solo daily's does", "[daily][daily-two]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& economy = loaded.content->economy();
    REQUIRE(economy.ladder.enabled);
    REQUIRE_FALSE(economy.daily.ladder);  // the shipped daily opens no lengths
    const auto& tier = economy.ladder.lengths.front();
    const MapDef* boss = loaded.content->FindMapByStage(tier.easy_boss);
    REQUIRE(boss != nullptr);
    REQUIRE(boss->boss);
    const std::string date = Day(4);
    const DailyPlan plan = PlanDaily(*loaded.content, date);
    REQUIRE(plan.has_partner());
    // The same arenas, the last one the tier's easy boss beaten: once a normal online run, once the day's co-op daily.
    const auto beaten = [&](const std::string& day) {
        test::Harness h(loaded.content);
        if (!day.empty()) REQUIRE(h.rc.CountCoopDaily(day, 0).ok());
        for (int arena = 1; arena <= tier.arenas; ++arena) {
            OnlineArenaEarnings award = ClearAward(*loaded.content, 1000);
            if (arena == tier.arenas) award.boss = tier.easy_boss;
            REQUIRE(h.rc.RecordOnlineEarnings(99, plan.character_id, arena, award, false, 0, day).ok());
        }
        REQUIRE(h.rc.BankOnlineEarnings(99, true).ok());
        return h.rc.profile().stats.bosses_beaten;
    };
    const auto normal = beaten("");
    CHECK(normal.count("boss:" + boss->boss->unit_class) == 1);
    CHECK(normal.count(tier.id + ":easy") == 1);
    const auto daily = beaten(date);
    CHECK(daily.count("boss:" + boss->boss->unit_class) == 1);  // the boss itself, as solo's daily keeps it
    CHECK(daily.count(tier.id + ":easy") == 0);                 // no length opened
}

TEST_CASE("DAILY FOR TWO: a profile file with a bad co-op daily or checkpoint day is refused", "[daily][daily-two][persistence]") {
    Profile p;
    p.coop_daily.push_back(DailyRecord{"2026-12-20", "chris", "chris_bsaa", "short", 5000, 2, 4, false, true, 1});
    p.coop_daily_best = p.coop_daily.front();
    OnlineRunCheckpoint cp;
    cp.first_epoch = 9;
    cp.character_id = "chris";
    cp.daily_date = "2026-12-20";
    OnlineArenaEarnings a{10, 10, 100, Rating::C, false};
    a.score = 5000;
    cp.arenas.push_back(a);
    p.online_run = cp;
    const std::string text = SerializeProfile(p);
    const auto back = ParseProfile(text);
    REQUIRE(back.ok());
    CHECK(back->profile.coop_daily == p.coop_daily);
    REQUIRE(back->profile.coop_daily_best);
    CHECK(*back->profile.coop_daily_best == *p.coop_daily_best);
    REQUIRE(back->profile.online_run);
    CHECK(back->profile.online_run->daily_date == "2026-12-20");
    CHECK(back->profile.online_run->arenas.front().score == 5000);
    // Each edit signed again, so only the field itself can refuse it: a checkpoint's day that is no day, a score below
    // zero, a co-op daily that is not an object with its days.
    const auto signedAgain = [](nlohmann::json j) {
        j.erase("checksum");
        const std::string body = j.dump();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
        j["checksum"] = std::string("fnv1a64:") + hex;
        return j.dump(2);
    };
    const nlohmann::json good = nlohmann::json::parse(text);
    CHECK(ParseProfile(signedAgain(good)).ok());  // the signing itself is sound
    nlohmann::json badDay = good;
    badDay["online_run"]["daily"] = "tomorrow";
    CHECK_FALSE(ParseProfile(signedAgain(badDay)).ok());
    nlohmann::json badScore = good;
    badScore["online_run"]["arenas"][0]["score"] = -1;
    CHECK_FALSE(ParseProfile(signedAgain(badScore)).ok());
    nlohmann::json badCoop = good;
    badCoop["coop_daily"] = nlohmann::json::array();
    CHECK_FALSE(ParseProfile(signedAgain(badCoop)).ok());
}
