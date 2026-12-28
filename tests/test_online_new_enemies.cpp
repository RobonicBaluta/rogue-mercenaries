// The new enemies online (2026-12-23, desk new-enemies-online, the "Online: the same run as solo" workshop's X): the host's run
// plans the variants, plaga forms, travelling guests, mods folder enemies and big ones breaking in as solo's; what the next arena
// brings crosses in the intermission view (format 18), what each PC holds in the readiness pulse, the live ones' looks and tricks
// in the heartbeat's units block (640 bytes); the host makes only what both PCs hold (online_new_enemies::Gate).
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_new_enemies.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace ne = rmre5::online_new_enemies;
namespace aw = rmre5::netprobe::arena_wire;
namespace np = rmre5::netprobe;
namespace im = rmre5::online_intermission;

namespace {

std::shared_ptr<const Content> Shipped() {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    return loaded.content;
}

std::uint32_t Bit(const Content& c, const std::string& cls) {
    const int i = ne::IndexOf(ne::Classes(c), cls);
    REQUIRE(i >= 0);
    return 1u << i;
}

std::uint8_t VariantBit(const Content& c, const std::string& id) {
    const int i = ne::VariantIndex(c, id);
    REQUIRE(i >= 0);
    return static_cast<std::uint8_t>(1u << i);
}

aw::Message Pulse(bool host) {
    aw::Message m;
    m.slot = host ? 0 : 1;
    m.senderIsHost = host;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Ready;
    m.snapshot.sequence = 3;
    return m;
}

aw::Message Heartbeat(const np::ArenaHud& hud) {
    aw::Message m = Pulse(true);
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud = hud;
    return m;
}

const std::vector<PlayerSpot> kPlayers{{0, {0, 0, 0}}, {1, {100, 0, 0}}};

// A two-player online run on the host, played arena by arena.
struct OnlineRun {
    std::shared_ptr<const Content> content;
    std::unique_ptr<HostSession> host;
    std::array<std::uint32_t, 2> revision{0, 0};
    double now = 2.0;
    std::vector<SpawnRequest> asked;  // every spawn the host's director asked for

    OnlineRun(std::shared_ptr<const Content> c, std::uint64_t seed) : content(std::move(c)) {
        host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
        host->SetInstalledEnemyMods({"shrieker", "requiem_licker"});
        const auto started = host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1);
        INFO(started.message);
        REQUIRE(started.ok());
    }
    CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice, false});
    }
    void ClearAll() {
        for (int n = 0; n < 900 && host->remaining(); ++n, now += 1.0) {
            for (const auto& request : host->Tick(now, kPlayers)) {
                REQUIRE(host->Spawned(request.ticket));
                asked.push_back(request);
                KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.enemy_class = request.unit_class;
                REQUIRE(host->Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
            }
        }
        REQUIRE(host->remaining() == 0);
        REQUIRE(host->FinishArena(now).ok());
        now += 1.0;
        REQUIRE(Do(0, CommandKind::ResultsReady).status.ok());
        REQUIRE(Do(1, CommandKind::ResultsReady).status.ok());
        REQUIRE(Do(0, CommandKind::ChooseReward).status.ok());
        REQUIRE(Do(1, CommandKind::ChooseReward).status.ok());
        for (int s = 0; s < 2; ++s) {
            if (const auto grants = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, grants->revision));
        }
        REQUIRE(Do(0, CommandKind::LeaveShop).status.ok());
        REQUIRE(Do(1, CommandKind::LeaveShop).status.ok());
        REQUIRE(host->phase() == Phase::RouteSelection);
        for (int seat = 0; seat < 2; ++seat) {
            if (host->PendingElementChoice(seat)) REQUIRE(Do(seat, CommandKind::ChooseElement, rmre5::online_run::kRandomElementChoice).status.ok());
        }
    }
    // The next layer's route to an arena (no stop, no boss) that `pick` likes, or none.
    template <class Pick>
    std::optional<std::size_t> RouteTo(Pick pick) const {
        const auto& state = host->controller()->state();
        const auto& next = state.run_map.layers.at(static_cast<std::size_t>(state.map_layer + 1));
        const auto& choices = host->controller()->RouteChoices();
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].node < 0) continue;
            const RunMapNode& node = next[static_cast<std::size_t>(choices[i].node)];
            const MapDef* map = content->FindMapByStage(node.map_key);
            if (!node.stop && !node.champion && map != nullptr && !map->boss && pick(node)) return i;
        }
        return std::nullopt;
    }
    void Vote(std::size_t route) {
        REQUIRE(Do(0, CommandKind::VoteRoute, route).status.ok());
        REQUIRE(Do(1, CommandKind::VoteRoute, route).status.ok());
        REQUIRE(host->ResolvedRouteVote());
    }
    void Begin() {
        now += 10.0;
        const auto begun = host->BeginNextArena(host->controller()->PlannedMapKey(), now);
        INFO(begun.message);
        REQUIRE(begun.ok());
    }
};

}  // namespace

TEST_CASE("Online new enemies: what an arena brings crosses in 8 bytes, a stray byte refused", "[online][online_new_enemies]") {
    const ne::Extras e{0x8001'0203u, 0x15, 9};
    std::array<std::uint8_t, ne::kBytes> bytes{};
    ne::Put(bytes.data(), e);
    CHECK(bytes == std::array<std::uint8_t, ne::kBytes>{0x03, 0x02, 0x01, 0x80, 0x15, 9, 0, 0});
    const auto back = ne::Get(bytes.data());
    REQUIRE(back);
    CHECK(*back == e);
    auto stray = bytes;
    stray[6] = 16;  // past Project Bingo's three parts and the Zealots among the Majini
    CHECK_FALSE(ne::Get(stray.data()));
    stray = bytes;
    stray[7] = 4;  // past the two Kijuju looks (test_online_kijuju.cpp)
    CHECK_FALSE(ne::Get(stray.data()));
    stray = bytes;
    stray[5] = ne::kMaxMods + 1;  // past the mods' numbers
    CHECK_FALSE(ne::Get(stray.data()));
    CHECK(ne::Extras{}.Empty());
    CHECK_FALSE(e.Empty());
}

TEST_CASE("Online new enemies: the classes an arena can bring are one list on both PCs, within 32", "[online][online_new_enemies]") {
    const auto c = Shipped();
    const std::vector<std::string> list = ne::Classes(*c);
    CHECK(list.size() <= ne::kMaxClasses);
    CHECK(list.size() == 19);  // with economy.json of 2026-12-23: a new class past 32 would never come online
    CHECK(std::is_sorted(list.begin(), list.end()));
    for (const char* cls : {"uEm0b", "uEm0c", "uEm0d", "uEm0e", "uEm10", "uEm21", "uEm24", "uEm27", "uEm32"}) {
        INFO(cls);
        CHECK(ne::IndexOf(list, cls) >= 0);
    }
    // Each plaga form, variant and mod by its number.
    CHECK(ne::PlagaClass(*c, 1) == "uEm0d");
    CHECK(ne::PlagaClass(*c, 8) == "uEm0b");
    CHECK(ne::PlagaClass(*c, 3).empty());
    CHECK(ne::VariantIndex(*c, "shield") == 0);
    CHECK(ne::VariantIndex(*c, "leech") == 4);
    CHECK(ne::VariantIndex(*c, "nope") == -1);
    const int shrieker = ne::ModIndex(*c, "shrieker");
    REQUIRE(shrieker > 0);
    REQUIRE(ne::ModOf(*c, static_cast<std::uint8_t>(shrieker)));
    CHECK(ne::ModOf(*c, static_cast<std::uint8_t>(shrieker))->id == "shrieker");
    CHECK(ne::ModOf(*c, 0) == nullptr);
    // Within the lists; a bit past them is a malformed message.
    CHECK(ne::Fits(*c, ne::Extras{Bit(*c, "uEm27"), VariantBit(*c, "leech"), static_cast<std::uint8_t>(shrieker)}));
    CHECK_FALSE(ne::Fits(*c, ne::Extras{1u << 25, 0, 0}));
    CHECK_FALSE(ne::Fits(*c, ne::Extras{0, 0x80, 0}));
    CHECK_FALSE(ne::Fits(*c, ne::Extras{0, 0, 31}));
    // The log's line.
    CHECK(ne::Line(*c, {}) == "none");
    CHECK(ne::Line(*c, ne::Extras{Bit(*c, "uEm0d") | Bit(*c, "uEm27"), VariantBit(*c, "shield"), static_cast<std::uint8_t>(shrieker)}) ==
          "uEm0d uEm27 variants shield mod shrieker");
}

TEST_CASE("Online new enemies: the host makes a class from elsewhere, a plaga or a variant's weapon only when both PCs hold it",
          "[online][online_new_enemies]") {
    const auto c = Shipped();
    const std::set<std::string> stage0 = ne::StageClasses(*c, 0);  // Public Assembly
    // The Kijuju looks too since 2026-12-28 (uEm1d here: test_online_kijuju.cpp).
    CHECK(stage0 == std::set<std::string>{"uEm10", "uEm11", "uEm1d", "uEm20", "uEm21"});
    const ne::Extras host = ne::Held(*c, [](const std::string&) { return true; }, [](std::int64_t) { return true; }, 0);
    ne::Extras guest = host;
    guest.classes &= ~Bit(*c, "uEm27");
    guest.classes &= ~Bit(*c, "uEm0c");
    guest.variants = static_cast<std::uint8_t>(guest.variants & ~VariantBit(*c, "bomber"));

    // The stage's own classes need no word: both PCs load them with the stage.
    for (const char* cls : {"uEm10", "uEm20", "uEm21"}) {
        INFO(cls);
        const auto v = ne::Gate(*c, host, std::nullopt, false, stage0, cls, 0, "");
        CHECK(v.allow.unit);
        CHECK_FALSE(v.wait);
    }
    // A Kijuju look is the stage's own too; one the host dresses waits for the guest's word that it dresses it as well, one the
    // host cannot dress has nothing to wait for (test_online_kijuju.cpp).
    CHECK(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm1d", 0, "").allow.unit);
    CHECK_FALSE(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm1d", 0, "").wait);
    ne::Extras dressing = host;
    dressing.looks = ne::kLookBits;
    CHECK(ne::Gate(*c, dressing, std::nullopt, false, stage0, "uEm1d", 0, "").allow.unit);
    CHECK(ne::Gate(*c, dressing, std::nullopt, false, stage0, "uEm1d", 0, "").wait);
    // A class from elsewhere waits for the guest's word on this arena: none yet, or only the last arena's (not fresh).
    for (const auto& [said, fresh] : {std::pair{false, false}, std::pair{true, false}, std::pair{false, true}}) {
        const auto v = ne::Gate(*c, host, said ? std::optional<ne::Extras>(guest) : std::nullopt, fresh, stage0, "uEm27", 0, "");
        CHECK_FALSE(v.allow.unit);
        CHECK(v.wait);
    }
    // Then it comes when the guest holds it, and leaves the arena when it does not (no more waiting).
    auto v = ne::Gate(*c, host, guest, true, stage0, "uEm24", 0, "");
    CHECK(v.allow == ne::Allow{});
    CHECK_FALSE(v.wait);
    v = ne::Gate(*c, host, guest, true, stage0, "uEm27", 0, "");
    CHECK_FALSE(v.allow.unit);
    CHECK_FALSE(v.wait);
    // Nor when the host's own PC lacks it.
    ne::Extras hostWithout = host;
    hostWithout.classes &= ~Bit(*c, "uEm24");
    CHECK_FALSE(ne::Gate(*c, hostWithout, guest, true, stage0, "uEm24", 0, "").allow.unit);
    // A class no extras name (the stage's own, a boss's) is never held back.
    CHECK(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm99", 0, "").allow.unit);

    // A carrier's plaga: its form held by both, or it comes without it (no wait: the Majini itself is the stage's).
    v = ne::Gate(*c, host, guest, true, stage0, "uEm10", 1, "");
    CHECK(v.allow.unit);
    CHECK(v.allow.plaga);
    v = ne::Gate(*c, host, guest, true, stage0, "uEm10", 4, "");  // Kipepeo, uEm0c: not on the guest's PC
    CHECK(v.allow.unit);
    CHECK_FALSE(v.allow.plaga);
    CHECK_FALSE(v.wait);
    CHECK_FALSE(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm10", 1, "").allow.plaga);  // before the guest's word
    CHECK_FALSE(ne::Gate(*c, host, guest, true, stage0, "uEm10", 3, "").allow.plaga);           // no such form

    // A variant: its weapon held by both, or it comes plain; one without a weapon needs nothing.
    v = ne::Gate(*c, host, guest, true, stage0, "uEm10", 0, "shield");
    CHECK(v.allow.variant);
    v = ne::Gate(*c, host, guest, true, stage0, "uEm10", 0, "bomber");
    CHECK(v.allow.unit);
    CHECK_FALSE(v.allow.variant);
    for (const char* kind : {"brute", "runner", "leech"}) {
        INFO(kind);
        CHECK(ne::Gate(*c, host, std::nullopt, false, stage0, "uEm10", 0, kind).allow.variant);
    }
    CHECK_FALSE(ne::Gate(*c, host, guest, true, stage0, "uEm10", 0, "nope").allow.variant);

    // What both hold: the classes and variants of both, the host's mod.
    const ne::Extras both = ne::Both(ne::Extras{0b1011, 0b110, 3}, ne::Extras{0b0110, 0b011, 5});
    CHECK(both == ne::Extras{0b0010, 0b010, 3});
}

TEST_CASE("Online new enemies: the same map again loads again only for what its own enemies do not bring", "[online][online_new_enemies]") {
    const auto c = Shipped();
    const int shrieker = ne::ModIndex(*c, "shrieker");
    // Public Assembly brings its Cephalo carriers (plaga 1) and the Chainsaw Majini and Big Man: nothing to load.
    CHECK_FALSE(ne::NeedsLoad(*c, {}, 0));
    CHECK_FALSE(ne::NeedsLoad(*c, ne::Extras{Bit(*c, "uEm0d") | Bit(*c, "uEm20"), 0, 0}, 0));
    // A guest from elsewhere, another plaga form, a variant's weapon: loaded again.
    CHECK(ne::NeedsLoad(*c, ne::Extras{Bit(*c, "uEm27"), 0, 0}, 0));
    CHECK(ne::NeedsLoad(*c, ne::Extras{Bit(*c, "uEm0b"), 0, 0}, 0));
    CHECK(ne::NeedsLoad(*c, ne::Extras{0, VariantBit(*c, "shield"), 0}, 0));
    // A variant without a weapon, a mod's look alone: no.
    CHECK_FALSE(ne::NeedsLoad(*c, ne::Extras{0, VariantBit(*c, "brute"), static_cast<std::uint8_t>(shrieker)}, 0));
    // The Spencer Mansion has the Executioner itself (online too since 2026-12-23).
    CHECK_FALSE(ne::NeedsLoad(*c, ne::Extras{Bit(*c, "uEm27"), 0, 0}, 700));
    // What extras ask to load.
    const ne::Loads loads = ne::LoadsOf(*c, ne::Extras{Bit(*c, "uEm0d") | Bit(*c, "uEm27"),
                                                       static_cast<std::uint8_t>(VariantBit(*c, "shield") | VariantBit(*c, "brute")),
                                                       static_cast<std::uint8_t>(shrieker)});
    CHECK(loads.classes == std::vector<std::string>{"uEm0d", "uEm27"});
    CHECK(loads.arms == std::vector<std::int64_t>{459104});  // the shield's; the Brute has none
    REQUIRE(loads.mod);
    CHECK(loads.mod->id == "shrieker");
}

TEST_CASE("Online new enemies: the next arena's extras cross with the destination in the intermission view", "[online][online_new_enemies]") {
    im::View view;
    view.epoch = 10;
    view.revision = 1;
    view.phase = im::Phase::Chosen;
    view.destination = 0;
    view.extras = ne::Extras{0x0004'0001u, 0x05, 3};
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(view, body));
    CHECK(body[3] == im::wire::kViewFormat);
    CHECK(im::wire::kViewFormat == 20);  // 18 with the extras alone; 19 since the Nightmare's traits byte before them (2026-12-23); 20 a stop's loan before that (2026-12-28)
    CHECK(body[im::wire::kExtrasOffset] == 1);
    im::View got;
    REQUIRE(im::wire::DecodeBody(body, 10, 1, got));
    CHECK(got == view);
    REQUIRE(got.extras);
    CHECK(*got.extras == *view.extras);
    // Empty extras still say "none" (the flag), so the guest's PC loads nothing past the stage.
    view.extras = ne::Extras{};
    REQUIRE(im::wire::EncodeBody(view, body));
    REQUIRE(im::wire::DecodeBody(body, 10, 1, got));
    REQUIRE(got.extras);
    CHECK(got.extras->Empty());
    // None: an older view's zero bytes.
    view.extras.reset();
    REQUIRE(im::wire::EncodeBody(view, body));
    for (std::size_t i = im::wire::kExtrasOffset; i < im::wire::kExtrasOffset + im::wire::kExtrasSize; ++i) CHECK(body[i] == 0);
    REQUIRE(im::wire::DecodeBody(body, 10, 1, got));
    CHECK_FALSE(got.extras);
    // Only with the destination; a stray flag or byte, a mod past the list: refused.
    im::View early = view;
    early.phase = im::Phase::Route;
    early.destination = -1;
    early.extras = ne::Extras{1, 0, 0};
    CHECK_FALSE(im::wire::ValidView(early));
    view.extras = ne::Extras{1, 0, 0};
    REQUIRE(im::wire::EncodeBody(view, body));
    auto bad = body;
    bad[im::wire::kExtrasOffset] = 2;
    CHECK_FALSE(im::wire::DecodeBody(bad, 10, 1, got));
    bad = body;
    bad[im::wire::kExtrasOffset + 1 + 6] = 16;  // past Project Bingo's three parts and the Zealots among the Majini
    CHECK_FALSE(im::wire::DecodeBody(bad, 10, 1, got));
    bad = body;
    bad[im::wire::kExtrasOffset + 1 + 7] = 4;  // past the two Kijuju looks
    CHECK_FALSE(im::wire::DecodeBody(bad, 10, 1, got));
    bad = body;
    bad[im::wire::kExtrasOffset + 1 + 6] = 1;  // the cult's arena (Project Bingo online, 2026-12-25)
    REQUIRE(im::wire::DecodeBody(bad, 10, 1, got));
    REQUIRE(got.extras);
    CHECK(got.extras->bingo == 1);
    bad = body;
    bad[im::wire::kExtrasOffset + 1 + 5] = ne::kMaxMods + 1;
    CHECK_FALSE(im::wire::DecodeBody(bad, 10, 1, got));
}

TEST_CASE("Online new enemies: a readiness pulse says what the sender's PC holds, only a pulse", "[online][online_new_enemies]") {
    aw::Message pulse = Pulse(false);
    pulse.loads = ne::Extras{0x0007'0101u, 0x1F, 4};
    aw::Packet packet{};
    REQUIRE(aw::Encode(pulse, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23)
    CHECK(packet[aw::kLoadsAt] == 1);
    aw::Message got;
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    REQUIRE(got.loads);
    CHECK(*got.loads == *pulse.loads);
    // Without: none (an older build's pulse).
    pulse.loads.reset();
    REQUIRE(aw::Encode(pulse, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    CHECK_FALSE(got.loads);
    // A heartbeat carries none; a stray byte beside the flag or after the loads is refused.
    aw::Message beat = Heartbeat(np::ArenaHud{});
    beat.loads = ne::Extras{1, 0, 0};
    CHECK_FALSE(aw::Encode(beat, packet));
    pulse.loads = ne::Extras{1, 0, 0};
    REQUIRE(aw::Encode(pulse, packet));
    // (The loads' last byte is the Kijuju looks the sender's PC dresses, two bits: a stray one is past them.)
    for (const auto& [at, value] : {std::pair{aw::kLoadsAt + 1, 1}, std::pair{aw::kLoadsAt + 4 + 7, 4}, std::pair{aw::kLoadsEnd, 1}}) {
        INFO(at);
        auto stray = packet;
        stray[at] = static_cast<std::uint8_t>(value);
        CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
    }
    // Project Bingo's parts in memory (2026-12-25): its byte, up to the three parts.
    auto withBingo = packet;
    withBingo[aw::kLoadsAt + 4 + 6] = 5;
    REQUIRE(aw::Decode(withBingo.data(), withBingo.size(), got));
    REQUIRE(got.loads);
    CHECK(got.loads->bingo == 5);
    withBingo[aw::kLoadsAt + 4 + 6] = 16;  // past the three parts and the Zealots among the Majini (8: their bit, never in a pulse)
    CHECK_FALSE(aw::Decode(withBingo.data(), withBingo.size(), got));
    // The Kijuju looks the sender's PC dresses (2026-12-28): the last byte, both looks' bits.
    auto withLooks = packet;
    withLooks[aw::kLoadsAt + 4 + 7] = 3;
    REQUIRE(aw::Decode(withLooks.data(), withLooks.size(), got));
    REQUIRE(got.loads);
    CHECK(got.loads->looks == 3);
    pulse.loads->looks = 2;
    REQUIRE(aw::Encode(pulse, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    REQUIRE(got.loads);
    CHECK(got.loads->looks == 2);
}

TEST_CASE("Online new enemies: the heartbeat names the host's variants, mod enemies and big ones for the guest's copies",
          "[online][online_new_enemies]") {
    np::ArenaHud hud;
    auto& units = hud.units.emplace();
    units.count = 3;
    units.list[0] = np::ArenaUnit{17, 2, 0, false, 0};  // a Bomber
    units.list[1] = np::ArenaUnit{23, 0, 10, false, 0};  // the Shrieker, from the mods folder
    units.list[2] = np::ArenaUnit{31, 0, 0, true, 6};    // a big one breaking in, its class's name
    const aw::Message m = Heartbeat(hud);
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23)
    CHECK(aw::kUnitsAt + aw::kUnitsSize == aw::kNightmareAt);
    CHECK(packet[aw::kUnitsAt] == 1);
    CHECK(packet[aw::kUnitsAt + 1] == 3);
    aw::Message got;
    REQUIRE(aw::Decode(packet.data(), packet.size(), got));
    REQUIRE(got.snapshot.hud);
    REQUIRE(got.snapshot.hud->units);
    CHECK(*got.snapshot.hud->units == units);
    // None: the block is zero.
    auto none = m;
    none.snapshot.hud->units.reset();
    REQUIRE(aw::Encode(none, packet));
    for (std::size_t i = aw::kUnitsAt; i < aw::kUnitsAt + aw::kUnitsSize; ++i) CHECK(packet[i] == 0);
    // Malformed: the same enemy twice, a name without a break-in, a variant past the list, an entry that says nothing, no
    // network id, a stray entry after the count.
    for (const auto& [i, bad] : {std::pair{1, np::ArenaUnit{17, 1, 0, false, 0}}, std::pair{1, np::ArenaUnit{40, 0, 0, false, 3}},
                                 std::pair{1, np::ArenaUnit{40, 9, 0, false, 0}}, std::pair{1, np::ArenaUnit{40, 0, 0, false, 0}},
                                 std::pair{1, np::ArenaUnit{0, 1, 0, false, 0}}, std::pair{5, np::ArenaUnit{40, 1, 0, false, 0}}}) {
        auto wrong = m;
        wrong.snapshot.hud->units->list[static_cast<std::size_t>(i)] = bad;
        CHECK_FALSE(aw::Encode(wrong, packet));
    }
    REQUIRE(aw::Encode(m, packet));
    auto stray = packet;
    stray[aw::kUnitsAt + 4 + 3 * 6] = 1;  // past the count
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
    stray = packet;
    stray[aw::kUnitsAt + 4 + 4] = 2;  // a break-in flag is 0 or 1
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), got));
}

TEST_CASE("Online new enemies: the host's run plans them as solo's and asks for them; the view names what the next arena brings",
          "[online][online_new_enemies]") {
    const auto c = Shipped();
    // Seeds whose second layer has an arena with plaga carriers or variants (about 1 in 8 of an arena's fitting enemies is a
    // variant, so counted over a few).
    int found = 0, plagas = 0, variants = 0, variantArenas = 0;
    for (std::uint64_t seed = 1; seed < 120 && found < 6; ++seed) {
        OnlineRun run(c, seed);
        run.ClearAll();
        const auto route = run.RouteTo([](const RunMapNode& n) { return !n.variants.empty() || !n.plagas.empty(); });
        if (!route) continue;
        ++found;
        INFO("seed " << seed);
        run.Vote(*route);
        const auto& state = run.host->controller()->state();
        const RunMapNode* node = &state.run_map.layers.at(static_cast<std::size_t>(state.map_layer)).at(static_cast<std::size_t>(state.map_node));
        // What the host's view says the next arena brings: the node's plaga forms, variants, guests, big one, mod.
        const ne::Extras extras = ne::Planned(*c, *run.host->controller());
        for (const int type : run.host->controller()->PlannedPlagas()) CHECK((extras.classes & Bit(*c, ne::PlagaClass(*c, type))) != 0);
        for (const std::string& id : run.host->controller()->PlannedVariants()) CHECK((extras.variants & VariantBit(*c, id)) != 0);
        for (const std::string& g : node->guests) CHECK((extras.classes & Bit(*c, g)) != 0);
        if (!node->break_in.empty()) CHECK((extras.classes & Bit(*c, node->break_in)) != 0);
        CHECK(ne::Fits(*c, extras));
        // Through the wire, the guest's PC loads the same and decides the same about loading the map again.
        im::View view;
        view.epoch = 10;
        view.revision = 1;
        view.phase = im::Phase::Chosen;
        view.destination = run.host->controller()->PlannedMapKey();
        REQUIRE(rmre5::online_maps::Supported(view.destination));
        view.extras = extras;
        im::wire::Body body{};
        REQUIRE(im::wire::EncodeBody(view, body));
        im::View got;
        REQUIRE(im::wire::DecodeBody(body, 10, 1, got));
        REQUIRE(got.extras);
        CHECK(*got.extras == extras);
        CHECK(ne::LoadsOf(*c, *got.extras).classes == ne::LoadsOf(*c, extras).classes);
        // The arena: its director asks for them (the plaga in the placement fields, the variant by name).
        run.Begin();
        const std::size_t before = run.asked.size();
        run.ClearAll();
        for (std::size_t i = before; i < run.asked.size(); ++i) {
            const SpawnRequest& r = run.asked[i];
            for (const auto& [name, value] : r.fields) plagas += name == "plaga" && value > 0 ? 1 : 0;
            variants += r.variant.empty() ? 0 : 1;
            if (!r.variant.empty()) {
                CHECK(std::find(node->variants.begin(), node->variants.end(), r.variant) != node->variants.end());
            }
        }
        variantArenas += node->variants.empty() ? 0 : 1;
    }
    REQUIRE(found == 6);
    CHECK(plagas > 0);
    if (variantArenas > 0) CHECK(variants > 0);
    CHECK(variantArenas > 0);
}

TEST_CASE("Online new enemies: the host's run plans big ones breaking in, and a mod enemy's call brings more", "[online][online_new_enemies]") {
    const auto c = Shipped();
    int breakIns = 0, mods = 0;
    for (std::uint64_t seed = 1; seed < 40; ++seed) {
        OnlineRun run(c, seed);
        for (const auto& layer : run.host->controller()->state().run_map.layers) {
            for (const RunMapNode& node : layer) {
                breakIns += node.break_in.empty() ? 0 : 1;
                mods += node.mod_enemy.empty() ? 0 : 1;
                if (!node.break_in.empty()) {
                    const auto& classes = c->economy().break_ins.classes;
                    CHECK(std::find(classes.begin(), classes.end(), node.break_in) != classes.end());
                }
            }
        }
    }
    CHECK(breakIns > 0);
    CHECK(mods > 0);  // the host's mods folder's (SetInstalledEnemyMods)
    // The Shrieker's call on the host's run, in an arena: more come.
    OnlineRun run(c, 7);
    double t = run.now;
    std::vector<SpawnRequest> standing;
    for (int n = 0; n < 5; ++n, t += 1.0) {
        for (const auto& request : run.host->Tick(t, kPlayers)) {
            REQUIRE(run.host->Spawned(request.ticket));
            standing.push_back(request);
        }
    }
    const int left = run.host->remaining();
    const int came = run.host->CallReinforcements(2, t);
    CHECK(came > 0);
    CHECK(came <= 2);
    CHECK(run.host->remaining() == left);  // out of the arena's count: the heartbeat's target is its opening count
    CHECK(run.host->CallReinforcements(2, std::numeric_limits<double>::quiet_NaN()) == 0);
    // The arena still clears, the called ones among its kills.
    for (const SpawnRequest& r : standing) {
        KillEvent kill;
        kill.now = t;
        kill.by_player = true;
        kill.enemy_class = r.unit_class;
        REQUIRE(run.host->Killed(r.ticket, 0, kill).counted);
    }
    run.now = t + 1.0;
    run.ClearAll();
}

TEST_CASE("Online new enemies: a spawn waiting for the partner's word is no failure; a call online keeps the arena's count",
          "[online][online_new_enemies][director]") {
    MapDef map;
    map.id = "test";
    map.name = "Test";
    map.stage = 1;
    map.max_alive = 2;
    map.min_player_distance = 0.0;
    map.special_after = 0.0;
    map.points = {{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}};
    map.roster = {MapEnemy{"uEm10", {}, {}, 1, 1.0}};
    ArenaThreat now;
    now.break_in = ArenaThreat::BreakIn{MapEnemy{"uEm27", {}, {}, 1, 1.0}, 9000, 0.0, "Executioner"};
    // The big one asked for at once, put off six times (more than a failure's three tries), then made.
    Director d(map, 10, 1, 3, now);
    int deferred = 0, id = 0;
    bool made = false;
    for (double t = 0.0; t < 60.0 && !made; t += 0.5) {
        for (const SpawnRequest& r : d.Tick(t, std::nullopt)) {
            if (r.break_in && deferred < 6) {
                d.SpawnFailed(r.ticket, false);
                ++deferred;
            } else {
                d.Spawned(r.ticket, "u" + std::to_string(++id));
                made = made || r.break_in;
            }
        }
    }
    CHECK(deferred == 6);
    CHECK(made);
    CHECK(d.break_in_done());
    // Counted failures: three tries, then dropped (as before).
    Director f(map, 10, 1, 3, now);
    int failed = 0;
    for (double t = 0.0; t < 60.0; t += 0.5) {
        for (const SpawnRequest& r : f.Tick(t, std::nullopt)) {
            if (r.break_in) {
                f.SpawnFailed(r.ticket);
                ++failed;
            } else {
                f.Spawned(r.ticket, "f" + std::to_string(++id));
            }
        }
    }
    CHECK(failed == 3);

    // A call online: out of the places not asked for yet; the count stays.
    Director c(map, 6, 1, 3);
    REQUIRE(c.Tick(0.0, std::nullopt).size() == 2);  // the alive cap
    CHECK(c.CallIn(map.roster.front(), 2, 1.0, false) == 2);
    CHECK(c.budget() == 6);
    CHECK(c.calls_waiting() == 2);
    CHECK(c.CallIn(map.roster.front(), 5, 1.0, false) == 2);  // 6 - 2 asked for - 2 waiting
    CHECK(c.CallIn(map.roster.front(), 2, 1.0, false) == 0);  // none left
    CHECK(c.budget() == 6);
    // A big one still to come keeps its place.
    ArenaThreat later;
    later.break_in = ArenaThreat::BreakIn{MapEnemy{"uEm27", {}, {}, 1, 1.0}, 9000, 0.9, "Executioner"};
    Director k(map, 4, 1, 3, later);
    REQUIRE(k.Tick(0.0, std::nullopt).size() == 2);
    CHECK(k.CallIn(map.roster.front(), 2, 1.0, false) == 1);  // 4 - 2 asked for - 1 kept for him
    CHECK(k.budget() == 4);
    // Solo's call grows the count, as before.
    Director s(map, 6, 1, 3);
    REQUIRE(s.Tick(0.0, std::nullopt).size() == 2);
    CHECK(s.CallIn(map.roster.front(), 2, 1.0) == 2);
    CHECK(s.budget() == 8);
}

TEST_CASE("Online new enemies: a spawn online keeps the look its profile names (the megaphone Majini's head)", "[online][online_new_enemies]") {
    // MrPatriot's report (2026-12-24, "Megaphone Majini Is Kinda Headless Online"): the host left out every placement field but the
    // plaga, so the look initializer drew the megaphone Majini (one look) a random one and he came headless on both PCs.
    const auto content = Shipped();
    int megaphones = 0;
    for (const MapDef& map : content->maps()) {
        if (map.boss) continue;
        for (const MapEnemy& enemy : map.roster) {
            if (enemy.unit_class != "uEm21") continue;
            REQUIRE_FALSE(enemy.profiles.empty());
            for (const EnemyProfile& profile : enemy.profiles) {
                ++megaphones;
                const SpawnFields online = ne::OnlinePlacementFields(profile.fields, 0);
                REQUIRE(online.size() == 1);
                CHECK(online[0].first == "montage");
                CHECK(online[0].second == 0.0);
            }
        }
    }
    CHECK(megaphones >= 8);

    // The plaga crosses beside it; what the message cannot carry stays off; the last look named wins, as in the descriptor.
    const SpawnFields fields{{"armed", 1}, {"montage", 3}, {"attribute", 1048576}, {"plaga", 2}, {"montage", 7}};
    CHECK(ne::OnlinePlacementFields(fields, 2) == SpawnFields{{"plaga", 2.0}, {"montage", 7.0}});
    CHECK(ne::OnlinePlacementFields(fields, 0) == SpawnFields{{"montage", 7.0}});
    // No look named: the draw's (a plain Majini's random head), and one the wire's byte cannot carry is left to it too.
    CHECK(ne::OnlinePlacementFields({{"armed", 1}}, 0).empty());
    CHECK(ne::OnlinePlacementFields({{"montage", -1}}, 0).empty());
    CHECK(ne::OnlinePlacementFields({{"montage", 255}}, 0).empty());
    CHECK(ne::OnlinePlacementFields({{"montage", 254}}, 0) == SpawnFields{{"montage", 254.0}});
}
