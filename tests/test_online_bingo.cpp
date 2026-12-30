// Project Bingo online (2026-12-25, desk project-bingo-online): each PC's word in the lobby and what both run, the lobby's
// chip and lines, MOD SETTINGS' line, the mod's class ids in RE5's enemy message and a Zealot's weapon across it, the part in
// the arena's extras both ways, El Gigante's arena on the wire, and GIANT SLAYERS from the host's clear to each PC's feats.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/bingo_prompt.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_bingo.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_new_enemies.h"
#include "rm/achievements.h"
#include "rm/content.h"
#include "rm/profile.h"
#include "rm/project_bingo.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;
namespace ob = rmre5::online_bingo;
namespace ne = rmre5::online_new_enemies;
namespace om = rmre5::online_maps;
namespace aw = rmre5::netprobe::arena_wire;

namespace {

std::shared_ptr<const Content> Shipped() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

}  // namespace

TEST_CASE("Project Bingo online: each PC's word crosses the lobby and both run only what both have", "[online][online_bingo]") {
    CHECK(ob::VersionCode("V2 \"Build 177\"") == "V2");
    CHECK(ob::VersionCode("V3") == "V3");
    CHECK(ob::VersionCode("") == "X");
    // What a PC may run online: El Gigante only with V3; nothing of a version not known.
    CHECK(ob::OnlineParts("V3", ob::kAll) == ob::kAll);
    CHECK(ob::OnlineParts("V2", ob::kAll) == (ob::kCult | ob::kSisters));
    CHECK(ob::OnlineParts("X", ob::kAll) == 0);
    CHECK(ob::OnlineParts("V3", ob::kSisters | ob::kGiant) == (ob::kSisters | ob::kGiant));  // no 4GB Patch: no Zealots
    // The host's word, encoded on its PC and read on the guest's: the same.
    const ob::Status host{"V3", ob::kAll}, guest{"V3", ob::kSisters | ob::kGiant};
    for (const ob::Status& s : {host, guest, ob::Status{"V2", ob::kCult | ob::kSisters}, ob::Status{}}) {
        const auto back = ob::Decode(ob::Encode(s));
        REQUIRE(back);
        CHECK(*back == s);
    }
    CHECK(ob::Encode(host) == "V3:7");
    CHECK(ob::Encode(ob::Status{}).empty());
    // An older build's word, or a stray one, is none of these.
    for (const char* bad : {"V3", "V3:8", ":7", "V3:77", "v3:7", "TOOLONG:7"}) CHECK_FALSE(ob::Decode(bad));
    // What both run: the same version, the parts both may.
    CHECK(ob::Shared(host, guest) == (ob::kSisters | ob::kGiant));
    CHECK(ob::Shared(guest, host) == (ob::kSisters | ob::kGiant));
    CHECK(ob::Shared(host, ob::Status{"V2", ob::kCult | ob::kSisters}) == 0);  // another version: none of it
    CHECK(ob::Shared(host, ob::Status{}) == 0);
    CHECK(ob::Parts(ob::kCult | ob::kGiant) == StringSet{std::string(bingo::kCult), std::string(bingo::kGiant)});
    CHECK(ob::Bits(ob::Parts(ob::kAll)) == ob::kAll);
    // BROWSE HOSTS' digits: the host's word as its lobby's number, read back on the browsing PC.
    CHECK(ob::LobbyDigits(host) == "37");
    CHECK(ob::FromLobbyDigits("37") == host);
    CHECK(ob::BrowseTag(ob::FromLobbyDigits(ob::LobbyDigits(host))) == "BINGO V3");
    CHECK(ob::BrowseTag(ob::FromLobbyDigits("")).empty());
    CHECK(ob::BrowseTag(ob::FromLobbyDigits("30")).empty());  // V3 with nothing it may run online
    CHECK(ob::FromLobbyDigits("38") == ob::Status{});          // past the three parts
}

TEST_CASE("Project Bingo online: the lobby's chip, the line under each player and MOD SETTINGS' line", "[online][online_bingo]") {
    const ob::Status v3{"V3", ob::kAll}, v2{"V2", ob::kCult | ob::kSisters}, noPatch{"V3", ob::kSisters | ob::kGiant}, none{};
    CHECK(ob::Chip(v3, std::nullopt) == "PROJECT BINGO V3");  // the host alone
    CHECK(ob::Chip(v3, v3) == "PROJECT BINGO V3");
    CHECK(ob::Chip(v3, v2) == "PROJECT BINGO: NOT THIS RUN");
    CHECK(ob::Chip(v3, none) == "PROJECT BINGO: NOT THIS RUN");
    CHECK(ob::Chip(none, none).empty());
    CHECK(ob::Line(v3, v3) == "V3 READY");
    CHECK(ob::Line(v3, std::nullopt) == "V3 READY");
    CHECK(ob::Line(none, v3) == "NOT INSTALLED");
    CHECK(ob::Line(none, none).empty());
    CHECK(ob::Line(v3, v2) == "V3, PARTNER V2");
    CHECK(ob::Line(noPatch, v3) == "NO 4GB PATCH: NO ZEALOTS");
    CHECK(ob::Line(v2, v2) == "V2 READY, NO EL GIGANTE");
    CHECK(ob::Line(ob::Status{"X", 0}, v3) == "UNKNOWN VERSION");
    CHECK(ob::SettingsOnline("V3", ob::kAll, true) == "ONLINE READY (V3)");
    CHECK(ob::SettingsOnline("V2", ob::kAll, true) == "V2: NO EL GIGANTE ONLINE");
    CHECK(ob::SettingsOnline("V3", ob::kSisters | ob::kGiant, false) == "NO 4GB PATCH: NO ZEALOTS ONLINE");
    CHECK(ob::SettingsOnline("", ob::kAll, true).empty());
}

TEST_CASE("Project Bingo online: the mod's enemies cross RE5's enemy message as its own class ids", "[online][online_bingo]") {
    std::set<std::uint32_t> ids;
    for (const std::string_view form : ob::kForms) {
        const std::uint32_t id = ob::NetClass(form);
        INFO(form);
        CHECK(ids.insert(id).second);
        CHECK(ob::FormOf(id) == form);
        CHECK((id >> 24) == 0x7F);  // a top byte none of the game's 4,355 ids beside 255 uses this way (research/re5-engine-map.md)
        // The host writes it into the message; the guest's receiver reads the same id from the same bytes.
        std::array<std::uint8_t, 0x40> packet{};
        packet[9] = 0xFF;
        ob::PutClass(packet.data(), id);
        CHECK(ob::ClassIn(packet.data()) == id);
        CHECK(!ob::PartOfForm(form).empty());
    }
    CHECK(ob::NetClass("uEm10") == 0);
    CHECK(ob::NetClass("nothing") == 0);
    CHECK(ob::FormOf(ob::kNetClassBase).empty());
    CHECK(ob::FormOf(0x03001000u).empty());  // uEm10's own: the game's
    CHECK(ob::PartOfForm(bingo::kLeader) == bingo::kCult);
    CHECK(ob::PartOfForm(bingo::kSisterB) == bingo::kSisters);
    CHECK(ob::PartOfForm(bingo::kElGigante) == bingo::kGiant);
    // A Zealot's scythe and flail: RE5's receiver gives their low 16 bits the item category 0x70000; the guest takes them back.
    CHECK(ob::ZealotArm(0x52453501));
    CHECK(ob::ZealotArm(0x52453502));
    CHECK_FALSE(ob::ZealotArm(0x70100));
    CHECK_FALSE(ob::ZealotArm(-1));
    CHECK(ob::RestoreArm(0x73501) == 0x52453501u);
    CHECK(ob::RestoreArm(0x73502) == 0x52453502u);
    CHECK(ob::RestoreArm(0x70100) == 0x70100u);  // a game weapon stays
    CHECK(ob::RestoreArm(0x7015F) == 0x7015Fu);
}

TEST_CASE("Project Bingo online: the next arena's part goes in its extras, and the guest's pulse says what it holds", "[online][online_bingo]") {
    const auto c = Shipped();
    // The host's view: the cult's arena.
    ne::Extras view;
    view.bingo = ob::kCult;
    std::array<std::uint8_t, ne::kBytes> bytes{};
    ne::Put(bytes.data(), view);
    CHECK(bytes[6] == ob::kCult);
    const auto back = ne::Get(bytes.data());
    REQUIRE(back);
    CHECK(*back == view);
    CHECK_FALSE(back->Empty());
    CHECK(ne::Fits(*c, *back));
    // Both PCs load the classes and weapons its Zealots are built on with the stage.
    const ne::Loads loads = ne::LoadsOf(*c, view);
    for (const char* cls : {"uEm10", "uEm14"}) CHECK(std::count(loads.classes.begin(), loads.classes.end(), std::string(cls)) == 1);
    for (const std::int64_t arm : {0x7015F, 0x70151, 0x70168}) CHECK(std::count(loads.arms.begin(), loads.arms.end(), arm) == 1);
    CHECK(ne::Line(*c, view).find("project bingo cult") != std::string::npos);
    ne::Extras sisters;
    sisters.bingo = ob::kSisters;
    const ne::Loads sl = ne::LoadsOf(*c, sisters);
    CHECK(std::count(sl.classes.begin(), sl.classes.end(), std::string("uEm22")) == 1);
    CHECK(sl.arms.empty());
    // The guest's pulse: what its PC holds; what both hold is what the host may make as the mod's own.
    ne::Extras hostHeld, guestHeld;
    hostHeld.bingo = ob::kCult | ob::kSisters;
    guestHeld.bingo = ob::kSisters;
    CHECK(ne::Both(hostHeld, guestHeld).bingo == ob::kSisters);
    const ne::Extras held = ne::Held(*c, [](const std::string&) { return false; }, [](std::int64_t) { return false; }, 0, ob::kGiant);
    CHECK(held.bingo == ob::kGiant);
    // The Zealots among the Majini (the "Los Iluminados on every map" workshop, 2026-12-25): their own bit in the view, the
    // cult's classes and weapons with the stage; the lobby's word and the guest's pulse stay the cult's (their files).
    CHECK(ob::BitOf(bingo::kZealots) == ob::kZealots);
    CHECK(ob::PartOf(ob::kZealots) == bingo::kZealots);
    CHECK((ob::kZealots & ob::kAll) == 0);
    CHECK(ob::Names(ob::kZealots) == "zealots");
    const StringSet lobby = ob::Parts(ob::kAll | ob::kZealots);  // never a lobby part
    CHECK(lobby.size() == 3);
    CHECK(lobby.count(std::string(bingo::kZealots)) == 0);
    ne::Extras mix;
    mix.bingo = ob::kZealots;
    ne::Put(bytes.data(), mix);
    CHECK(bytes[6] == ob::kZealots);
    const auto mixBack = ne::Get(bytes.data());
    REQUIRE(mixBack);
    CHECK(*mixBack == mix);
    CHECK(ne::Fits(*c, *mixBack));
    const ne::Loads ml = ne::LoadsOf(*c, mix);
    for (const char* cls : {"uEm10", "uEm14"}) CHECK(std::count(ml.classes.begin(), ml.classes.end(), std::string(cls)) == 1);
    for (const std::int64_t arm : {0x7015F, 0x70151, 0x70168}) CHECK(std::count(ml.arms.begin(), ml.arms.end(), arm) == 1);
    CHECK(std::count(ml.classes.begin(), ml.classes.end(), std::string("uEm22")) == 0);
    CHECK(ne::Line(*c, mix).find("project bingo zealots") != std::string::npos);
    CHECK(bingo::FilesOf(bingo::kZealots) == bingo::kCult);
    CHECK(bingo::FilesOf(bingo::kSisters) == bingo::kSisters);
}

TEST_CASE("Project Bingo online: El Gigante's arena rides the carrier row and fits the wire", "[online][online_bingo]") {
    const auto c = Shipped();
    const auto& pb = c->economy().project_bingo;
    REQUIRE(pb.enabled);
    REQUIRE(pb.giant.key >= 0);
    om::RegisterCampaignAreas(*c);
    const MapDef* giant = c->FindMapByStage(pb.giant.key);
    REQUIRE(giant != nullptr);
    REQUIRE(giant->boss);
    CHECK(om::IsSpecial(pb.giant.key));
    CHECK(om::IsCarried(pb.giant.key));
    CHECK(om::Supported(pb.giant.key));
    CHECK_FALSE(om::IsCampaign(pb.giant.key));
    CHECK(om::NativeRow(pb.giant.key) == om::kCampaignCarrierRow);
    CHECK(om::NativeStage(pb.giant.key) == giant->LoadedStage());  // the Savanna
    CHECK(om::IsCampaign(om::NativeStage(pb.giant.key)));
    // One byte on the wire, read back as his key on the other PC, no other key's.
    const std::uint8_t code = om::WireCode(pb.giant.key);
    CHECK(code >= om::kSpecialWireFirst);
    CHECK(code < 32);
    CHECK(om::FromWire(code) == pb.giant.key);
    CHECK(std::string(om::Name(pb.giant.key)) == giant->name);
    // Every byte still names at most one key.
    std::set<int> keys;
    for (int b = 0; b < 0xFF; ++b) {
        const int key = om::FromWire(b);
        if (key < 0) continue;
        CHECK(om::WireCode(key) == b);
        CHECK(keys.insert(key).second);
    }
    // Not a key of the game's, nor past the room: refused.
    CHECK_FALSE(om::RegisterSpecial(3, 109, "a Duo row"));
    CHECK_FALSE(om::RegisterSpecial(150, 109, "a campaign key"));
    CHECK_FALSE(om::RegisterSpecial(93, 430, "on a Mercenaries stage"));
}

TEST_CASE("El Gigante online: each PC sees its own Climb and only the rider sees Cut", "[online][online_bingo]") {
    using namespace rmre5::bingoprompt;
    constexpr std::uintptr_t giant = 100, rebecca = 200, wesker = 300;
    Watch host{giant}, guest{giant};
    // MrPatriot's run: on the host all four calls per update said no. A request accepted on
    // the other PC can still start a guest climb. Neither PC should wait for a host yes.
    for (unsigned i = 0; i < 4; ++i) {
        host.See(i == 0 ? rebecca : 0, i, false, 1.0);
        guest.See(i == 1 ? wesker : 0, i, i == 1, 1.0);
    }
    CHECK(host.For(rebecca, 0, 1.01, true, nullptr) == Cue::Approach);
    CHECK(guest.For(wesker, 1, 1.01, true, nullptr) == Cue::Climb);
    CHECK(guest.For(rebecca, 0, 1.01, true, nullptr) == Cue::None);
    CHECK(guest.For(wesker, 0, 1.01, true, nullptr) == Cue::None);
    Mount mount{giant, wesker, 1, 1, 0};
    CHECK(guest.For(wesker, 1, 1.02, true, &mount) == Cue::None);
    mount.phase = 4;
    CHECK(host.For(rebecca, 0, 5.0, false, &mount) == Cue::None);
    CHECK(guest.For(wesker, 1, 5.0, false, &mount) == Cue::Cut);
    CHECK(guest.For(rebecca, 1, 5.0, false, &mount) == Cue::None);
    CHECK(guest.For(wesker, 0, 5.0, false, &mount) == Cue::None);
    mount.phase = 5;
    mount.presses = 19;
    CHECK(guest.For(wesker, 1, 6.0, false, &mount) == Cue::Cut);
    ++mount.presses;
    CHECK(guest.For(wesker, 1, 6.1, false, &mount) == Cue::None);
    mount.phase = 7;  // thrown off
    mount.presses = 4;
    CHECK(guest.For(wesker, 1, 6.2, false, &mount) == Cue::None);

    // The host can take the next opening. The three null checks after slot 0 do not overwrite it.
    host.See(rebecca, 0, true, 12.0);
    for (unsigned i = 1; i < 4; ++i) host.See(0, i, false, 12.0);
    CHECK(host.For(rebecca, 0, 12.01, true, nullptr) == Cue::Climb);
    mount = {giant, rebecca, 0, 4, 0};
    CHECK(host.For(rebecca, 0, 16.0, false, &mount) == Cue::Cut);
    CHECK(guest.For(wesker, 1, 16.0, false, &mount) == Cue::None);
}

TEST_CASE("El Gigante online: closing the window or mounting either giant cancels the last prompt", "[online][online_bingo]") {
    using namespace rmre5::bingoprompt;
    Watch first{100}, second{101};
    first.See(200, 1, true, 2.0);
    CHECK(first.For(200, 1, 2.01, false, nullptr) == Cue::None);
    CHECK(first.For(200, 1, 2.02, true, nullptr) == Cue::None);
    first.See(200, 1, true, 3.0);
    CHECK(first.For(200, 1, 3.2, true, nullptr) == Cue::None);
    first.See(200, 1, true, 4.0);
    const Mount mount{101, 200, 1, 4, 0};
    CHECK(first.For(200, 1, 4.01, true, &mount) == Cue::None);
    CHECK(second.For(200, 1, 4.01, false, &mount) == Cue::Cut);
    CHECK(first.For(200, 1, 4.02, true, nullptr) == Cue::None);
    CHECK(std::string(Label(Cue::None, false)).empty());
    CHECK(std::string(Label(Cue::Climb, false)) == "[F]   CLIMB");
    CHECK(std::string(Label(Cue::Cut, false)) == "TAP [V]   CUT");
    CHECK(std::string(Label(Cue::Climb, true)) == "[X]   CLIMB");
    CHECK(std::string(Label(Cue::Cut, true)) == "TAP [X]   CUT");
}

TEST_CASE("Project Bingo online: who climbed is V3's rider slot against each seat's RE5 slot", "[online][online_bingo]") {
    // RE5's slots from game work (the host's +0x578, this PC's +0x574): the host may be slot 1 and the guest slot 0.
    const auto both = ob::ClimbersOf(0x03, 0, 1);
    CHECK((both.host && both.guest));
    const auto hostOnly = ob::ClimbersOf(0x02, 1, 0);  // the host is RE5's slot 1: his climb is bit 1
    CHECK((hostOnly.host && !hostOnly.guest));
    const auto guestOnly = ob::ClimbersOf(0x02, 0, 1);
    CHECK((!guestOnly.host && guestOnly.guest));
    const auto none = ob::ClimbersOf(0x0C, 0, 1);  // slots 2 and 3: neither seat's
    CHECK((!none.host && !none.guest));
    const auto unread = ob::ClimbersOf(0x03, -1, 1);  // a slot not read: that seat never counts
    CHECK((!unread.host && unread.guest));
    const auto same = ob::ClimbersOf(0x01, 0, 0);  // one slot for both seats: not two players
    CHECK((!same.host && !same.guest));
    CHECK_FALSE(ob::ClimbersOf(0x10, 4, 1).host);  // a slot past V3's four
}

TEST_CASE("Project Bingo online: who climbed El Gigante crosses in the clear, and both is GIANT SLAYERS", "[online][online_bingo][achievements]") {
    // The host's clear: each seat's flag, read the same on the guest's PC; a flag past it refused.
    rmre5::netprobe::ArenaClear clear{Rating::A, 46, 30, 18, 50, 4};
    rmre5::netprobe::ArenaClearDetail detail;
    detail.seats[0] = {4, 2, 1, 6, true, false, true};
    detail.seats[1] = {0, 9, 0, 0, false, true, true};
    clear.detail = detail;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 11;
    m.recipientChallenge = 12;
    m.snapshot.epoch = 5;
    m.snapshot.sequence = 9;
    m.snapshot.target = 30;
    m.snapshot.remaining = 0;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Cleared;
    m.snapshot.stage = 0;
    m.snapshot.result = clear;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message back;
    REQUIRE(aw::Decode(packet.data(), packet.size(), back));
    REQUIRE(back.snapshot.result);
    REQUIRE(back.snapshot.result->detail);
    CHECK(back.snapshot.result->detail->seats == detail.seats);
    CHECK(back.snapshot.result->detail->seats[0].climbed);
    CHECK(back.snapshot.result->detail->seats[1].climbed);
    const std::size_t flags = aw::kClearDetailAt + aw::kClearSeatsAt + aw::kClearSeatSize + 8;
    CHECK(packet[flags] == (2 | 4));  // the guest: hit, climbed
    packet[flags] = 64;  // 8, 16 and 32 are the boss's knife, its other hits and the build's stats since 2026-12-28
    aw::Message stray;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), stray));

    // The feat: online, El Gigante beaten, both on his back.
    achievements::ArenaFacts f;
    f.online = true;
    f.boss = true;
    f.boss_key = "boss:" + std::string(bingo::kElGigante);
    f.both_climbed = true;
    CHECK(achievements::ArenaFeats(f).count("giant_slayers") == 1);
    CHECK(achievements::KnownFeat("giant_slayers"));
    auto alone = f;
    alone.both_climbed = false;
    CHECK(achievements::ArenaFeats(alone).count("giant_slayers") == 0);
    auto other = f;
    other.boss_key = "boss:uEm40";
    CHECK(achievements::ArenaFeats(other).count("giant_slayers") == 0);
    auto solo = f;
    solo.online = false;
    CHECK(achievements::ArenaFeats(solo).count("giant_slayers") == 0);

    // A PC's record keeps it, read back the same; never without a boss beaten.
    Profile p;
    OnlineRunCheckpoint cp;
    cp.first_epoch = 9;
    cp.character_id = "chris";
    OnlineArenaEarnings a{30, 20, 500, Rating::S, false};
    a.boss = Shipped()->economy().project_bingo.giant.key;
    a.both_climbed = true;
    cp.arenas.push_back(a);
    p.online_run = cp;
    const auto parsed = ParseProfile(SerializeProfile(p));
    REQUIRE(parsed.ok());
    REQUIRE(parsed.value().profile.online_run.has_value());
    CHECK(parsed.value().profile.online_run->arenas == cp.arenas);
    auto j = nlohmann::json::parse(SerializeProfile(p));
    j["online_run"]["arenas"][0].erase("boss");
    CHECK_FALSE(ParseProfile(j.dump()).ok());
}

TEST_CASE("Project Bingo online: an arena's award with both on El Gigante counts GIANT SLAYERS once; another boss's is refused", "[online][online_bingo][achievements]") {
    const auto content = Shipped();
    const auto& pb = content->economy().project_bingo;
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& ch : content->characters())
        if (ch.enabled && !ch.tester_only) names.push_back({ch.id, ch.name, ch.short_name});
    nlohmann::json j = nlohmann::json::parse(R"({"schema": 1, "points": {"bronze": 10, "silver": 25, "gold": 50, "platinum": 100},
        "tier_metals": ["bronze", "bronze", "silver", "gold", "platinum"], "tier_credits": [100, 250, 500, 1000, 2500],
        "tabs": [{"id": "career", "name": "CAREER"}, {"id": "feats", "name": "FEATS"}], "achievements": []})");
    j["achievements"].push_back({{"id", "feat-giant-slayers"}, {"tab", "feats"}, {"name", "Giant Slayers"}, {"icon", "crown"},
                                 {"metal", "gold"}, {"feat", "giant_slayers"}, {"text", "Both on his back."}});
    std::string error;
    auto cat = achievements::LoadCatalogue(j.dump(), names, &error);
    INFO(error);
    REQUIRE(cat.has_value());
    test::Harness h(content);
    h.rc.SetAchievements(std::make_shared<const achievements::Catalogue>(std::move(*cat)));
    h.rc.SetClockHour([] { return 12; });
    const auto& credits = content->economy().credits;
    const auto paid = static_cast<std::int64_t>(std::llround(static_cast<double>(credits.per_kill) * 6 +
                                                             static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(Rating::A)]));
    OnlineArenaEarnings a{30, 6, paid, Rating::A, false};
    a.own_kills = 3;
    a.boss = pb.giant.key;
    a.both_climbed = true;
    const std::string who = names.front().id;
    const Status first = h.rc.RecordOnlineEarnings(5, who, 1, a);
    INFO(first.message);
    REQUIRE(first.ok());
    const auto got = h.rc.TakeAchievements();
    CHECK(std::any_of(got.begin(), got.end(), [](const auto& e) { return e.id == "feat-giant-slayers"; }));
    // Both on another boss's back (Uroboros, a boss arena too), the same run's next arena: no such award.
    auto other = a;
    other.boss = 103;
    const Status refused = h.rc.RecordOnlineEarnings(5, who, 2, other);
    CHECK_FALSE(refused.ok());
    CHECK(refused.message == "online award does not match the run economy");
    other.both_climbed = false;  // the same arena without it is fine
    CHECK(h.rc.RecordOnlineEarnings(5, who, 2, other).ok());
}
