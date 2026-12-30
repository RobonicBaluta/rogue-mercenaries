// The flamethrower's stream in its element's colour, and online both players' streams on both PCs (desk next-things-for-online,
// the "Online: the next batch" workshop's G, its last piece, 2026-12-28; adapters/re5/src/flame_streams.h): what a fire writes as
// its stream's id, whose stream each PC shows in which slot, the host's word carrying both seats' flamethrowers to the guest's PC
// (with their levels), the look a flame takes as solo's, its reach by level, and the partner's copy's flame kept going.
#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/flame_streams.h"
#include "rm/content.h"
#include "test_support.h"

namespace flame = rmre5::flamestream;
namespace gw = rmre5::online_gunwire;

namespace {

std::shared_ptr<const rm::Content> LoadContent() {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}

rm::WeaponInstance Flamethrower(rm::Element element, bool evolved, int level) {
    rm::WeaponInstance w;
    w.base_id = "flamethrower";
    w.elements = {element};
    w.element_evolved = evolved;
    w.level = level;
    return w;
}

}  // namespace

TEST_CASE("flame streams: what a fire writes as its stream's id", "[flame_streams]") {
    // No look: the game's own fire runs (its flame and its hits).
    CHECK_FALSE(flame::StreamIdAtFire(false, true));
    CHECK_FALSE(flame::StreamIdAtFire(false, false));
    // A look: an id no effect has (the flame's sound plays, no flame and no hits come); with the sound off, none at all.
    CHECK(flame::StreamIdAtFire(true, true) == flame::kSilentStreamId);
    CHECK(flame::StreamIdAtFire(true, false) == 0u);
    // The fire stops the game's own stream first, never the silent one or none.
    CHECK(flame::StopsOldStream(0x1234));
    CHECK_FALSE(flame::StopsOldStream(0));
    CHECK_FALSE(flame::StopsOldStream(flame::kSilentStreamId));
    // The game ends a fire by writing 0: until then the silent id says the flame goes on; any other id is the game's own stream
    // (a fire that did not come through the hook).
    CHECK(flame::StillFiring(flame::kSilentStreamId));
    CHECK_FALSE(flame::StillFiring(0));
    CHECK_FALSE(flame::StillFiring(0x1234));
    CHECK(flame::GameStreamUnderLook(0x1234));
    CHECK_FALSE(flame::GameStreamUnderLook(0));
    CHECK_FALSE(flame::GameStreamUnderLook(flame::kSilentStreamId));
}

TEST_CASE("flame streams online: each PC shows its own player's stream in slot 0 and the partner's in slot 1", "[flame_streams]") {
    CHECK(flame::SeatOfSlot(true, flame::kOwnSlot) == 0);
    CHECK(flame::SeatOfSlot(true, flame::kPartnerSlot) == 1);
    CHECK(flame::UsesPartnerLook(1, 200, 200));
    CHECK_FALSE(flame::UsesPartnerLook(2, 300, 200));  // P3 firing while P2 has Shock loaded
    CHECK_FALSE(flame::UsesPartnerLook(3, 400, 200));
    CHECK_FALSE(flame::UsesPartnerLook(1, 200, 300));  // stale gun copy
    CHECK_FALSE(flame::UsesPartnerLook(1, 0, 0));
    CHECK(flame::SeatOfSlot(false, flame::kOwnSlot) == 1);
    CHECK(flame::SeatOfSlot(false, flame::kPartnerSlot) == 0);
    // The host's player: a Cryo handgun and an evolved Cryo flamethrower at Lv 5; the guest's: a Shock flamethrower at Lv 2.
    const std::array<std::vector<gw::Gun>, 2> seats{
        std::vector<gw::Gun>{{0x0102, 2, false, 3}, {flame::kFlamethrowerItem, 2, true, 5}},
        std::vector<gw::Gun>{{flame::kFlamethrowerItem, 1, false, 2}}};
    const auto host = flame::FlamesFor(true, seats);
    const auto guest = flame::FlamesFor(false, seats);
    REQUIRE(host[flame::kOwnSlot]);
    REQUIRE(host[flame::kPartnerSlot]);
    CHECK(*host[flame::kOwnSlot] == flame::SeatFlame{rm::Element::Cryo, true, 5});
    CHECK(*host[flame::kPartnerSlot] == flame::SeatFlame{rm::Element::Shock, false, 2});
    // Both PCs show the same two streams, each its own player's in its own slot.
    CHECK(guest[flame::kOwnSlot] == host[flame::kPartnerSlot]);
    CHECK(guest[flame::kPartnerSlot] == host[flame::kOwnSlot]);
    // No flamethrower with an element (the word carries element guns only): the game's flame on both PCs.
    const std::array<std::vector<gw::Gun>, 2> plain{std::vector<gw::Gun>{{0x0102, 2, false, 1}}, std::vector<gw::Gun>{}};
    for (const bool onHost : {true, false}) {
        const auto none = flame::FlamesFor(onHost, plain);
        CHECK_FALSE(none[flame::kOwnSlot]);
        CHECK_FALSE(none[flame::kPartnerSlot]);
    }
    // An element past the known ones is none; a level the word did not say (an older host's) is 1; two flamethrowers: the first.
    CHECK_FALSE(flame::FlameOf({{flame::kFlamethrowerItem, gw::kElementKinds, false, 1}}));
    CHECK(flame::FlameOf({{flame::kFlamethrowerItem, 4, false, 0}})->level == 1);
    CHECK(flame::FlameOf({{flame::kFlamethrowerItem, 4, false, 3}, {flame::kFlamethrowerItem, 2, false, 1}})->element == rm::Element::Toxic);
}

TEST_CASE("flame streams online: the host's word carries both seats' flamethrowers to the guest's PC", "[flame_streams][online_gun_wire]") {
    const auto content = LoadContent();
    const rm::WeaponBaseDef* ft = content->FindWeapon("flamethrower");
    REQUIRE(ft != nullptr);
    CHECK(ft->game_item == flame::kFlamethrowerItem);  // the item whose look both PCs swap
    // The host's run: its player a Lv 4 Plague (evolved Toxic) flamethrower; the guest's a Lv 2 Shock one.
    std::vector<rm::WeaponInstance> hostGuns{Flamethrower(rm::Element::Toxic, true, 4)};
    std::vector<rm::WeaponInstance> guestGuns{Flamethrower(rm::Element::Shock, false, 2)};
    const std::array<std::vector<gw::Gun>, 2> seats{gw::SeatGuns(*content, hostGuns), gw::SeatGuns(*content, guestGuns)};
    const gw::Binding hostSide{4, 9, 345, 678, 21}, guestSide{9, 4, 678, 345, 21};
    const auto across = [&](std::uint32_t sequence, const std::array<std::vector<gw::Gun>, 2>& s) {
        gw::Message m;
        m.epoch = 21;
        m.sequence = sequence;
        gw::PutGuns(m, 0, s[0]);
        gw::PutGuns(m, 1, s[1]);
        gw::Packet p{};
        REQUIRE(gw::Encode(hostSide, m, p));
        gw::Message got;
        REQUIRE(gw::Decode(guestSide, p, got));
        CHECK_FALSE(gw::Decode(hostSide, p, got));  // only the guest's PC reads it
        return got;
    };
    const gw::Message got = across(3, seats);
    const std::array<std::vector<gw::Gun>, 2> heard{gw::GunsOf(got, 0), gw::GunsOf(got, 1)};
    CHECK(heard == seats);
    // The host shows them from its run, the guest's PC from the word: the same two streams, each PC's own player's first.
    const auto onHost = flame::FlamesFor(true, seats);
    const auto onGuest = flame::FlamesFor(false, heard);
    REQUIRE(onHost[flame::kOwnSlot]);
    REQUIRE(onHost[flame::kPartnerSlot]);
    CHECK(*onHost[flame::kOwnSlot] == flame::SeatFlame{rm::Element::Toxic, true, 4});
    CHECK(*onHost[flame::kPartnerSlot] == flame::SeatFlame{rm::Element::Shock, false, 2});
    CHECK(onGuest[flame::kOwnSlot] == onHost[flame::kPartnerSlot]);
    CHECK(onGuest[flame::kPartnerSlot] == onHost[flame::kOwnSlot]);
    // The guest's flamethrower levelled at the shop: the next message says so; an older one heard late changes nothing.
    gw::Inbox inbox;
    REQUIRE(inbox.Accept(got));
    guestGuns[0].level = 3;
    const gw::Message later = across(4, {gw::SeatGuns(*content, hostGuns), gw::SeatGuns(*content, guestGuns)});
    REQUIRE(inbox.Accept(later));
    CHECK(flame::FlameOf(gw::GunsOf(inbox.latest, 1))->level == 3);
    CHECK_FALSE(inbox.Accept(got));
    CHECK(flame::FlameOf(gw::GunsOf(inbox.latest, 1))->level == 3);
    CHECK(flame::FlamesFor(false, {gw::GunsOf(inbox.latest, 0), gw::GunsOf(inbox.latest, 1)})[flame::kOwnSlot]->level == 3);
}

TEST_CASE("flame streams: the look a flame takes, as solo's", "[flame_streams]") {
    // settings.h's defaults.
    const std::map<std::string, std::string> streams{
        {"shock", "effect\\efl\\wp\\wp21\\wp21e0|effect\\efl\\wp\\wp22\\wp2200"},
        {"cryo", "effect\\efl\\wp\\wp21\\wp21c0"},
        {"toxic", "effect\\efl\\wp\\wp21\\wp21d0"},
    };
    std::set<std::string> loaded{"effect\\efl\\wp\\wp21\\wp21c0", "effect\\efl\\wp\\wp22\\wp2200", "effect\\efl\\wp\\wp21\\wp21d0"};
    const auto inMemory = [&](const std::string& path) { return loaded.count(path) > 0; };
    const auto look = [&](rm::Element e, bool evolved) { return flame::PickLook({e, evolved, 1}, streams, inMemory); };
    CHECK(look(rm::Element::Cryo, false) == "effect\\efl\\wp\\wp21\\wp21c0");
    CHECK(look(rm::Element::Toxic, true) == "effect\\efl\\wp\\wp21\\wp21d0");  // no toxic_evolved entry: toxic's (Plague)
    // "a|b": the first one loaded (the recoloured stream not loaded: the stun rod's sparks).
    CHECK(look(rm::Element::Shock, false) == "effect\\efl\\wp\\wp22\\wp2200");
    loaded.insert("effect\\efl\\wp\\wp21\\wp21e0");
    CHECK(look(rm::Element::Shock, false) == "effect\\efl\\wp\\wp21\\wp21e0");
    // No entry (Inferno keeps its own flame; Explosive), or none loaded: the game's flame.
    CHECK_FALSE(look(rm::Element::Incendiary, false));
    CHECK_FALSE(look(rm::Element::Explosive, true));
    loaded.clear();
    CHECK_FALSE(look(rm::Element::Cryo, false));
    // An evolved flame's own entry when there is one, and only it ("" there: the flame for it).
    loaded = {"a", "b"};
    std::map<std::string, std::string> own{{"cryo", "a"}, {"cryo_evolved", "b"}};
    CHECK(flame::PickLook({rm::Element::Cryo, true, 1}, own, inMemory) == "b");
    CHECK(flame::PickLook({rm::Element::Cryo, false, 1}, own, inMemory) == "a");
    own["cryo_evolved"] = "";
    CHECK_FALSE(flame::PickLook({rm::Element::Cryo, true, 1}, own, inMemory));
    own["cryo"] = "|missing||a|";
    CHECK(flame::PickLook({rm::Element::Cryo, false, 1}, own, inMemory) == "a");
}

TEST_CASE("flame streams: a stream as long as its flamethrower's reach at its level", "[flame_streams]") {
    const auto content = LoadContent();
    const double perLevel = content->FindWeapon("flamethrower")->per_level.reach_m;
    CHECK(perLevel == Catch::Approx(1.25));
    CHECK(flame::ReachFactor(1, perLevel) == Catch::Approx(1.0));
    CHECK(flame::ReachFactor(0, perLevel) == Catch::Approx(1.0));  // a level not said
    CHECK(flame::ReachFactor(3, perLevel) == Catch::Approx(1.5));
    CHECK(flame::ReachFactor(5, perLevel) == Catch::Approx(2.0));  // 10 m at Lv 5
}

TEST_CASE("flame streams online: the partner's copy's flame kept going while it flames here", "[flame_streams]") {
    // Its fire not ended by the game (the silent id stands until the fire's end writes 0): on while the copy is in its fire
    // action, and for the hold after it.
    CHECK(flame::CopyFiring(flame::kSilentStreamId, false, ~0ul, true));
    CHECK(flame::CopyFiring(flame::kSilentStreamId, false, flame::kFireHoldMs - 1, false));
    // A silent id the game never ended (the copy grabbed mid-stream): off past the hold, so its look and its sound stop.
    CHECK_FALSE(flame::CopyFiring(flame::kSilentStreamId, false, ~0ul, false));
    CHECK_FALSE(flame::CopyFiring(flame::kSilentStreamId, true, flame::kFireHoldMs, false));
    // Nothing seen: off (the game's own stream on the copy is no fire of the look's).
    CHECK_FALSE(flame::CopyFiring(0, false, 10, true));
    CHECK_FALSE(flame::CopyFiring(0x1234, false, 10, true));
    // A fire seen: on for the hold, then while the copy stays in its fire action (the flame's sound off writes 0 at the fire).
    CHECK(flame::CopyFiring(0, true, flame::kFireHoldMs - 1, false));
    CHECK_FALSE(flame::CopyFiring(0, true, flame::kFireHoldMs, false));
    CHECK(flame::CopyFiring(0, true, 5000, true));
}

TEST_CASE("the host resolves each remote flame from its shooter even with P2's Shock look installed", "[flame_streams][online]") {
    const auto shock = Flamethrower(rm::Element::Shock, false, 2);
    auto plain = shock;
    plain.elements.clear();
    const auto cryo = Flamethrower(rm::Element::Cryo, true, 3);
    std::array<std::vector<rm::WeaponInstance>, 4> seats;
    seats[1] = {shock};
    seats[2] = {plain};
    seats[3] = {cryo};
    CHECK(flame::AttackingFlame(seats[1]) == rm::Element::Shock);
    CHECK_FALSE(flame::AttackingFlame(seats[2]));
    CHECK(flame::AttackingFlame(seats[3]) == rm::Element::Cryo);
    std::swap(seats[1], seats[2]);
    CHECK(flame::AttackingFlame(seats[2]) == rm::Element::Shock);
    CHECK_FALSE(flame::AttackingFlame(seats[1]));
}
