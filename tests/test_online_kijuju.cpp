// The Kijuju Majini online (2026-12-28, desk next-things-for-online, R "the Kijuju Majini"): the Town Majini in the campaign's
// clothes (uEm1d, uEm1e: majini_look.h) are no longer left out of online arenas. The host fields one dressed and marks its RE5
// enemy message (event 6) with the mod's id for the look; the partner's PC makes the look's fighter for that id and dresses the
// unit made; the look number crosses in the message's own byte. Both PCs load the looks with the stage (maps.json, no
// "offline"). The host marks a look's message only once the partner's PC has said it dresses it (its readiness pulse's
// Extras::looks): a game whose lookup is not the mod's makes nothing for a marked message.
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/majini_look.h"
#include "../adapters/re5/src/online_bingo.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_new_enemies.h"
#include "rm/content.h"
#include "rm/director.h"
#include "rm/profile.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;
namespace ob = rmre5::online_bingo;
namespace ne = rmre5::online_new_enemies;

namespace {

std::shared_ptr<const Content> Shipped() {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    return loaded.content;
}

// The id the guest's receiver composes from the message (0x0078FDD1..0x0078FDE5: byte 0x14, the word at 0x0A, byte 0x15).
std::uint32_t ReceiverId(const std::array<std::uint8_t, 0x40>& packet) {
    const std::uint32_t word = static_cast<std::uint32_t>(packet[0x0A]) | static_cast<std::uint32_t>(packet[0x0B]) << 8;
    return ((static_cast<std::uint32_t>(packet[0x14]) << 16 | word) << 8) | packet[0x15];
}

std::optional<double> Field(const SpawnFields& fields, const std::string& name) {
    std::optional<double> out;
    for (const auto& [n, v] : fields)
        if (n == name) out = v;
    return out;
}

RunController OnlineRun(const std::shared_ptr<const Content>& c) {
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    options.online = true;
    return RunController(c, Profile{}, options);
}

// A PC's readiness pulse as it goes on the wire and comes off it (online_extras.h): every class and weapon held, Project Bingo's
// parts none, the Kijuju looks it dresses (DressedLooks: `lookupOurs`, and per look its archive in memory or not).
ne::Extras Pulse(const Content& c, bool lookupOurs, const std::set<std::string>& looksInMemory) {
    const std::uint8_t looks = rmre5::DressedLooks(lookupOurs, [&](const char* look) {
        return rmre5::LookHeld{true, looksInMemory.count(look) != 0, true};
    });
    const ne::Extras held = ne::Held(c, [](const std::string&) { return true; }, [](std::int64_t) { return true; }, 0, 0, looks);
    std::array<std::uint8_t, ne::kBytes> wire{};
    ne::Put(wire.data(), held);
    const std::optional<ne::Extras> back = ne::Get(wire.data());
    REQUIRE(back);
    return *back;
}

}  // namespace

TEST_CASE("Kijuju looks online: a look crosses RE5's enemy message as the mod's own class id", "[online][online_kijuju]") {
    std::set<std::uint32_t> ids;
    for (const char* look : rmre5::kLooks) {
        INFO(look);
        const std::uint32_t id = rmre5::LookNetClass(look);
        CHECK(id != 0);
        CHECK(ids.insert(id).second);
        REQUIRE(rmre5::LookOfNetClass(id) != nullptr);
        CHECK(std::string_view(rmre5::LookOfNetClass(id)) == look);
        CHECK((id >> 24) == 0x7F);
        CHECK(rmre5::LookFighter(look) != nullptr);  // each is a look the director fields as a fighter
        // Not Project Bingo's (its own ids on the same message) and none of its ids is a look's.
        CHECK(ob::FormOf(id).empty());
        // The host's mark and the guest's receiver read the same id from the same bytes.
        std::array<std::uint8_t, 0x40> packet{};
        packet[9] = 0xFF;  // a dynamic enemy's message
        ob::PutClass(packet.data(), id);
        CHECK(ob::ClassIn(packet.data()) == id);
        CHECK(ReceiverId(packet) == id);
    }
    CHECK(ids == std::set<std::uint32_t>{0x7F524B01u, 0x7F524B02u});
    for (const std::string_view form : ob::kForms) CHECK(rmre5::LookOfNetClass(ob::NetClass(form)) == nullptr);
    // The game's own ids stay the game's: uEm10, uEm11, and the looks' own classes (DTI +0x20, read from the dump).
    for (const std::uint32_t game : {0x03001000u, 0x03001100u, 0x03001D00u, 0x03001E00u}) CHECK(rmre5::LookOfNetClass(game) == nullptr);
    CHECK(rmre5::LookOfNetClass(rmre5::kLookNetClassBase) == nullptr);
    CHECK(rmre5::LookOfNetClass(rmre5::kLookNetClassBase + 3) == nullptr);
    CHECK(rmre5::LookNetClass("uEm10") == 0);
    CHECK(rmre5::LookNetClass("uEm11") == 0);
    CHECK(rmre5::LookNetClass("") == 0);
    // Each look's bit in the guest's word (Extras::looks), within the wire's.
    std::uint8_t bits = 0;
    for (const char* look : rmre5::kLooks) {
        INFO(look);
        const std::uint8_t bit = rmre5::LookBit(look);
        CHECK(bit != 0);
        CHECK((bits & bit) == 0);
        bits = static_cast<std::uint8_t>(bits | bit);
    }
    CHECK(bits == ne::kLookBits);
    CHECK(rmre5::LookBit("uEm10") == 0);
    CHECK(rmre5::LookBit("uEm11") == 0);
}

TEST_CASE("Kijuju looks online: the guest's word on the looks it dresses crosses in the pulse's last byte", "[online][online_kijuju]") {
    ne::Extras e;
    e.classes = 0x0102'0304u;
    e.bingo = ob::kCult;
    e.looks = static_cast<std::uint8_t>(rmre5::LookBit("uEm1d") | rmre5::LookBit("uEm1e"));
    std::array<std::uint8_t, ne::kBytes> bytes{};
    ne::Put(bytes.data(), e);
    CHECK(bytes[7] == 3);
    const auto back = ne::Get(bytes.data());
    REQUIRE(back);
    CHECK(*back == e);
    CHECK_FALSE(e.Empty());
    ne::Extras only;
    only.looks = rmre5::LookBit("uEm1e");
    CHECK_FALSE(only.Empty());
    auto stray = bytes;
    stray[7] = 4;  // past the two looks
    CHECK_FALSE(ne::Get(stray.data()));
    // The host's own and the guest's: dressed where both PCs dress it.
    ne::Extras host;
    host.looks = rmre5::LookBit("uEm1d");
    CHECK(ne::Both(host, e).looks == rmre5::LookBit("uEm1d"));
    const auto c = Shipped();
    CHECK(ne::Fits(*c, only));
    ne::Extras past;
    past.looks = 4;
    CHECK_FALSE(ne::Fits(*c, past));
    CHECK(ne::Line(*c, only) == "kijuju looks uEm1e");
}

TEST_CASE("Kijuju looks online: the host fields a look dressed online only when its message is marked and the partner dresses it",
          "[online][online_kijuju]") {
    using rmre5::HostLookPlan;
    for (const char* look : rmre5::kLooks) {
        INFO(look);
        // Offline: dressed, its message the game's (no message at all), whatever the online words say.
        CHECK(HostLookPlan(look, true, false, false, false).dress);
        CHECK(HostLookPlan(look, true, false, false, false).netClass == 0);
        CHECK(HostLookPlan(look, true, false, true, true).netClass == 0);
        // Online with the mod's send and lookup, the partner's PC dressing it: dressed, its message marked with the look's id.
        CHECK(HostLookPlan(look, true, true, true, true).dress);
        CHECK(HostLookPlan(look, true, true, true, true).netClass == rmre5::LookNetClass(look));
        CHECK(std::string_view(HostLookPlan(look, true, true, true, true).why).empty());
        // Online without them here: the plain fighter, its message the fighter's own (the partner's PC makes the same plain one).
        CHECK_FALSE(HostLookPlan(look, true, true, false, true).dress);
        CHECK(HostLookPlan(look, true, true, false, true).netClass == 0);
        CHECK_FALSE(std::string_view(HostLookPlan(look, true, true, false, true).why).empty());
        // The partner's PC has not said it dresses it (its lookup not the mod's, the look not in memory there, no word yet):
        // plain on both, never a marked message its game would make nothing for.
        CHECK_FALSE(HostLookPlan(look, true, true, true, false).dress);
        CHECK(HostLookPlan(look, true, true, true, false).netClass == 0);
        CHECK_FALSE(std::string_view(HostLookPlan(look, true, true, true, false).why).empty());
        // No table from this game's code: plain everywhere.
        CHECK_FALSE(HostLookPlan(look, false, false, true, true).dress);
        CHECK_FALSE(HostLookPlan(look, false, true, true, true).dress);
        CHECK(HostLookPlan(look, false, true, true, true).netClass == 0);
    }
    // Any other class: nothing of a look's.
    CHECK_FALSE(HostLookPlan("uEm10", true, true, true, true).dress);
    CHECK(HostLookPlan("uEm10", true, true, true, true).netClass == 0);
}

TEST_CASE("Kijuju looks online: the partner's PC makes the look's fighter and dresses the unit made for it, once",
          "[online][online_kijuju]") {
    using rmre5::GuestLookPlan;
    using rmre5::TakesLook;
    for (const char* look : rmre5::kLooks) {
        INFO(look);
        const std::uint32_t id = rmre5::LookNetClass(look);
        const auto all = GuestLookPlan(id, true, true, true);
        REQUIRE(all.look != nullptr);
        CHECK(std::string_view(all.look) == look);
        CHECK(std::string_view(all.make) == rmre5::LookFighter(look));
        CHECK(all.dress);
        CHECK(std::string_view(all.why).empty());
        // Its archive not in memory here: the fighter, plain (never the look's own class: it would stand in a T-pose).
        const auto noArchive = GuestLookPlan(id, true, false, true);
        CHECK(std::string_view(noArchive.make) == rmre5::LookFighter(look));
        CHECK_FALSE(noArchive.dress);
        CHECK_FALSE(std::string_view(noArchive.why).empty());
        // No table from this game's code: plain.
        CHECK_FALSE(GuestLookPlan(id, false, true, true).dress);
        CHECK(std::string_view(GuestLookPlan(id, false, true, true).make) == rmre5::LookFighter(look));
        // The fighter's archive not in memory here: the Town Majini every online arena loads, plain.
        const auto noFighter = GuestLookPlan(id, true, true, false);
        CHECK(std::string_view(noFighter.make) == "uEm10");
        CHECK_FALSE(noFighter.dress);
    }
    // Any other id: not a look's; the game's own lookup goes on.
    CHECK(GuestLookPlan(0x03001000u, true, true, true).look == nullptr);
    CHECK(GuestLookPlan(0x03001000u, true, true, true).make == nullptr);
    CHECK_FALSE(GuestLookPlan(ob::NetClass(bingo::kZealot), true, true, true).dress);

    // The unit sEnemy::Create made for the answer takes the table once, while its table is still the game's.
    constexpr std::uintptr_t kFighterDti = 0x011EA8D4, kFighterTable = 0x00F71930, kLookTable = 0x12345678, kUnit = 0x2000;
    CHECK(TakesLook(kFighterDti, kFighterDti, kUnit, kFighterTable, kFighterTable, 0));
    CHECK_FALSE(TakesLook(kFighterDti, kFighterDti, kUnit, kFighterTable, kFighterTable, 0x3000));  // the message's unit made already
    CHECK_FALSE(TakesLook(0x011EA91C, kFighterDti, kUnit, kFighterTable, kFighterTable, 0));        // another class made meanwhile
    CHECK_FALSE(TakesLook(kFighterDti, kFighterDti, kUnit, kLookTable, kFighterTable, 0));          // already wearing a table not the game's
    CHECK_FALSE(TakesLook(kFighterDti, kFighterDti, 0, kFighterTable, kFighterTable, 0));           // nothing made
    CHECK_FALSE(TakesLook(kFighterDti, 0, kUnit, kFighterTable, kFighterTable, 0));                 // no answer of a look's
    CHECK_FALSE(TakesLook(kFighterDti, kFighterDti, kUnit, 0, 0, 0));                               // no table to compare with
}

TEST_CASE("Kijuju looks online: the guest's word names the looks its receiver dresses, none without the mod's lookup",
          "[online][online_kijuju]") {
    using rmre5::DressedLooks;
    using rmre5::LookHeld;
    const auto all = [](const char*) { return LookHeld{true, true, true}; };
    CHECK(DressedLooks(true, all) == ne::kLookBits);
    // The receiver's lookup not this mod's (another mod's or a trainer's patch there): its game makes nothing for a look's id.
    CHECK(DressedLooks(false, all) == 0);
    // Each kind of lack, as the receiver's plan has it.
    for (const LookHeld lack : {LookHeld{false, true, true}, LookHeld{true, false, true}, LookHeld{true, true, false}}) {
        CHECK(DressedLooks(true, [&](const char*) { return lack; }) == 0);
        CHECK_FALSE(rmre5::GuestLookPlan(rmre5::LookNetClass("uEm1d"), lack.tableReady, lack.lookLoaded, lack.fighterLoaded).dress);
    }
    // One look in memory (Public Assembly loads its men, not the women): that one alone.
    const auto men = [](const char* look) { return LookHeld{true, std::string_view(look) == "uEm1d", true}; };
    CHECK(DressedLooks(true, men) == rmre5::LookBit("uEm1d"));
}

TEST_CASE("Kijuju looks online: both sides, a partner whose lookup is not the mod's gets the plain fighter, never a marked message",
          "[online][online_kijuju]") {
    const auto c = Shipped();
    const std::set<std::string> stage0 = ne::StageClasses(*c, 0);
    const ne::Extras host = Pulse(*c, true, {"uEm1d", "uEm1e"});
    for (const bool lookupOurs : {true, false}) {
        INFO("partner's lookup ours " << lookupOurs);
        const ne::Extras guest = Pulse(*c, lookupOurs, {"uEm1d"});  // Public Assembly's loads
        for (const char* look : rmre5::kLooks) {
            INFO(look);
            // No word for this arena yet: it waits rather than go out plain or marked.
            const ne::Verdict early = ne::Gate(*c, host, guest, false, stage0, look, 0, "");
            CHECK(early.wait);
            const ne::Verdict v = ne::Gate(*c, host, guest, true, stage0, look, 0, "");
            CHECK_FALSE(v.wait);
            CHECK(v.allow.unit);
            const bool dresses = lookupOurs && std::string_view(look) == "uEm1d";
            CHECK(v.allow.look == dresses);
            const rmre5::HostLook spawn = rmre5::HostLookPlan(look, true, true, true, v.allow.look);
            CHECK(spawn.dress == dresses);
            // The message: the look's id only when the partner's receiver answers it; else the fighter's own (the game's).
            std::array<std::uint8_t, 0x40> packet{};
            packet[9] = 0xFF;
            const std::uint32_t fighterId = std::string_view(rmre5::LookFighter(look)) == "uEm10" ? 0x03001000u : 0x03001100u;
            ob::PutClass(packet.data(), spawn.netClass != 0 ? spawn.netClass : fighterId);
            const rmre5::GuestLook made = rmre5::GuestLookPlan(ReceiverId(packet), true, std::string_view(look) == "uEm1d", true);
            if (dresses) {
                REQUIRE(made.look != nullptr);
                CHECK(made.dress);
            } else {
                CHECK(made.look == nullptr);  // the game's own lookup makes the plain fighter
                CHECK(ReceiverId(packet) == fighterId);
            }
        }
    }
    // A partner that said nothing in time (OnlineNewEnemyVerdict lets the wait go after 5 s): plain, and the host's log says so.
    const ne::Verdict silent = ne::Gate(*c, host, std::nullopt, true, stage0, "uEm1d", 0, "");
    CHECK(silent.wait);
    CHECK_FALSE(silent.allow.look);
    // Each reason for a plain one is its own line: no word, the partner not dressing it, the host not dressing it itself (then
    // nothing to wait for).
    const ne::Extras partnerPlain = Pulse(*c, false, {"uEm1d"});
    const ne::Extras hostPlain = Pulse(*c, false, {"uEm1d", "uEm1e"});
    const ne::Verdict refused = ne::Gate(*c, host, partnerPlain, true, stage0, "uEm1d", 0, "");
    const ne::Verdict own = ne::Gate(*c, hostPlain, std::nullopt, false, stage0, "uEm1d", 0, "");
    CHECK_FALSE(own.wait);
    CHECK_FALSE(own.allow.look);
    CHECK(own.allow.unit);
    std::set<std::string> whys;
    for (const ne::Verdict& v : {silent, refused, own}) {
        CHECK_FALSE(std::string_view(v.lookWhy).empty());
        whys.insert(v.lookWhy);
    }
    CHECK(whys.size() == 3);
    CHECK(std::string_view(ne::Gate(*c, host, Pulse(*c, true, {"uEm1d"}), true, stage0, "uEm1d", 0, "").lookWhy).empty());
    // Any other class: no look to wait for.
    CHECK_FALSE(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm10", 0, "").wait);
    CHECK(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm10", 0, "").allow.look);
}

TEST_CASE("Kijuju looks online: both sides, a shipped look reaches the partner's PC as the same look with the host's look number",
          "[online][online_kijuju]") {
    const auto c = Shipped();
    RunController online = OnlineRun(c);
    int looksSeen = 0;
    for (const int stage : {0, 100}) {
        const std::optional<MapDef> arena = online.ArenaMap(stage);
        REQUIRE(arena);
        INFO("stage " << stage);
        for (std::uint64_t seed = 1; seed <= 6; ++seed) {
            Director d(*arena, 200, 1, seed);
            double now = 0.0;
            int id = 0;
            while (now < 400.0 && !d.complete()) {
                for (const SpawnRequest& r : d.Tick(now, std::nullopt)) {
                    const std::string unit = "u" + std::to_string(++id);
                    d.Spawned(r.ticket, unit);
                    d.Died(unit);
                    if (rmre5::LookFighter(r.unit_class) == nullptr) continue;
                    INFO(r.unit_class);
                    ++looksSeen;
                    const auto entry = std::find_if(arena->roster.begin(), arena->roster.end(),
                                                    [&](const MapEnemy& e) { return e.unit_class == r.unit_class; });
                    REQUIRE(entry != arena->roster.end());
                    // The host: its placement keeps the look the director named (one of the game's own for that look), and its
                    // spawn dresses it and marks its message.
                    const SpawnFields placed = ne::OnlinePlacementFields(r.fields, 0);
                    const std::optional<double> montage = Field(placed, "montage");
                    REQUIRE(montage.has_value());
                    CHECK(std::find(entry->montages.begin(), entry->montages.end(), static_cast<std::int64_t>(*montage)) != entry->montages.end());
                    // The partner's word: the looks its PC dresses with this stage's loads (both PCs load the same).
                    const std::set<std::string> loads = ne::StageClasses(*c, stage);
                    const ne::Extras guestPulse = Pulse(*c, true, loads);
                    const ne::Verdict verdict = ne::Gate(*c, Pulse(*c, true, loads), guestPulse, true, loads, r.unit_class, 0, "");
                    REQUIRE(verdict.allow.unit);
                    REQUIRE(verdict.allow.look);
                    const rmre5::HostLook host = rmre5::HostLookPlan(r.unit_class, true, true, true, verdict.allow.look);
                    REQUIRE(host.dress);
                    // The message: the mark and the unit's +0x1930 as one byte (the sender's 0x007881D0).
                    std::array<std::uint8_t, 0x40> packet{};
                    packet[9] = 0xFF;
                    ob::PutClass(packet.data(), host.netClass);
                    packet[0x16] = static_cast<std::uint8_t>(static_cast<int>(*montage));
                    // The guest: the same look, made as its fighter and dressed, with the host's look number (0x0078FE8B).
                    const rmre5::GuestLook guest = rmre5::GuestLookPlan(ReceiverId(packet), true, loads.count(r.unit_class) != 0, true);
                    REQUIRE(guest.look != nullptr);
                    CHECK(std::string_view(guest.look) == r.unit_class);
                    CHECK(std::string_view(guest.make) == rmre5::LookFighter(r.unit_class));
                    CHECK(guest.dress);
                    CHECK(static_cast<double>(packet[0x16]) == *montage);
                }
                now += 1.0;
            }
        }
    }
    CHECK(looksSeen > 20);
}

TEST_CASE("Kijuju looks online: online arenas field them and both PCs load them with the stage", "[online][online_kijuju]") {
    const auto c = Shipped();
    // No shipped roster entry is offline-only any more: the looks were the last.
    int looks = 0;
    for (const MapDef& m : c->maps()) {
        for (const MapEnemy& e : m.roster) {
            INFO(m.name << " " << e.unit_class);
            CHECK_FALSE(e.offline);
            looks += e.look ? 1 : 0;
        }
    }
    CHECK(looks == 8);
    RunController online = OnlineRun(c);
    const auto holds = [](const MapDef& m, const char* cls) {
        return std::any_of(m.roster.begin(), m.roster.end(), [&](const MapEnemy& e) { return e.unit_class == cls && e.look && e.weight > 0.0; });
    };
    // The host's arena (its director's roster): Public Assembly's men, Civilian Checkpoint's women.
    const std::optional<MapDef> assembly = online.ArenaMap(0);
    const std::optional<MapDef> checkpoint = online.ArenaMap(100);
    REQUIRE(assembly);
    REQUIRE(checkpoint);
    CHECK(holds(*assembly, "uEm1d"));
    CHECK(holds(*checkpoint, "uEm1e"));
    // Both PCs: the classes the stage loads with its own enemies, which the host's spawn gate counts as held on both.
    CHECK(ne::StageClasses(*c, 0).count("uEm1d") == 1);
    CHECK(ne::StageClasses(*c, 100).count("uEm1e") == 1);
    // A campaign area's roster loads as solo's on both PCs; a Duo stage (Public Assembly, 0) loads its own set data's enemies, and
    // its looks besides (StageLooks), with weapons both PCs hold whatever the stage (the Town Majini's of the two Duo stages).
    CHECK(rmre5::online_maps::IsCarried(100));
    CHECK_FALSE(rmre5::online_maps::IsCarried(0));
    const ne::Loads duo = ne::StageLooks(*c, 0);
    CHECK(duo.classes == std::vector<std::string>{"uEm1d"});
    CHECK_FALSE(duo.arms.empty());
    std::set<std::int64_t> majiniArms;
    for (const int stage : {0, 1}) {
        for (const MapEnemy& e : c->FindMapByStage(stage)->roster) {
            if (e.unit_class != "uEm10") continue;
            majiniArms.insert(e.arms.begin(), e.arms.end());
            for (const EnemyProfile& p : e.profiles)
                for (const auto& [field, value] : p.fields)
                    if (field == "arm") majiniArms.insert(static_cast<std::int64_t>(value));
        }
    }
    for (const std::int64_t arm : duo.arms) CHECK(majiniArms.count(arm) == 1);
    CHECK(ne::StageLooks(*c, 1).classes.empty());  // no look of its own
    CHECK(ne::StageLooks(*c, 100).classes == std::vector<std::string>{"uEm1e"});
    CHECK(ne::StageLooks(*c, -1).classes.empty());  // a PC that does not know the stage yet: none
    // ... and each look's fighter comes with it (resources.cpp AddLookFighters).
    std::vector<std::string> loads{"uEm1e", "uEm1d"};
    rmre5::AddLookFighters(loads);
    CHECK(std::count(loads.begin(), loads.end(), "uEm11") == 1);
    CHECK(std::count(loads.begin(), loads.end(), "uEm10") == 1);
}
