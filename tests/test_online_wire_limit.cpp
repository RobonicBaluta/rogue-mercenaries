// What RE5's network carries (adapters/re5/src/online_wire_limit.h) and the reward's parts (online_reward_codec.h). Until
// 2026-12-21 the reward went as one message of 1016 bytes, longer than any datagram RE5 builds: it never left, everything behind
// it waited, and RE5 dropped the partner once the queue was full (the user: 'error at "preparing rewards and choices"').
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

#include "../adapters/re5/src/drone_view.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_bonus.h"
#include "../adapters/re5/src/online_chest_codec.h"
#include "../adapters/re5/src/online_handshake_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_inventory_codec.h"
#include "../adapters/re5/src/online_lobby_gate.h"
#include "../adapters/re5/src/online_nemesis.h"
#include "../adapters/re5/src/online_reward_codec.h"
#include "../adapters/re5/src/online_run_card.h"
#include "../adapters/re5/src/online_selection_codec.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/online_stuck.h"
#include "../adapters/re5/src/online_supply.h"
#include "../adapters/re5/src/online_wire_limit.h"

using namespace rmre5;

namespace {
// RE5's queue for one partner, as its code works it: messages in order, whole ones only into each datagram, their bytes free
// again once the partner has said it got them.
struct Link {
    struct Message { std::size_t size; int tag; };
    std::size_t datagram = online_wire::kDatagram;
    int answers = 1;  // datagrams until the partner's word is back
    std::deque<Message> waiting;
    std::deque<std::pair<int, std::size_t>> flying;
    std::size_t used = 0;
    int slot = 0;
    bool dropped = false;
    std::vector<Message> arrived;

    void Push(std::size_t size, int tag = 0) {
        if (dropped) return;
        if (used + size + online_wire::kQueued > 0x2000) { dropped = true; return; }  // 0x80030032
        waiting.push_back({size, tag});
        used += size + online_wire::kQueued;
    }
    void Datagram() {
        ++slot;
        while (!flying.empty() && flying.front().first <= slot) { used -= flying.front().second; flying.pop_front(); }
        std::size_t room = datagram - online_wire::kDatagramHeader;
        while (!waiting.empty() && waiting.front().size + online_wire::kMessageHeader <= room) {
            room -= waiting.front().size + online_wire::kMessageHeader;
            flying.emplace_back(slot + answers, waiting.front().size + online_wire::kQueued);
            arrived.push_back(waiting.front());
            waiting.pop_front();
        }
    }
};

online_reward::Packet Whole(std::size_t used, std::uint8_t seed) {
    online_reward::Packet p{};
    for (std::size_t i = 0; i < used; ++i) p[i] = static_cast<std::uint8_t>(1 + (i * 7 + seed) % 255);
    return p;
}
}  // namespace

TEST_CASE("Online messages: each one fits the smallest datagram RE5 builds", "[online][online_wire]") {
    CHECK(online_wire::Fits(netprobe::arena_wire::kPacketSize));
    CHECK(online_wire::Fits(netprobe::arena_wire::kGroupPacketSize));
    CHECK(online_wire::Fits(netprobe::wire::kPacketSize));
    CHECK(online_wire::Fits(online_bonus::kPacketSize));
    CHECK(online_wire::Fits(online_chest::Packet{}.size()));
    CHECK(online_wire::Fits(online_intermission::wire::kPacketSize));
    CHECK(online_wire::Fits(online_inventory::kPacketSize));
    CHECK(online_wire::Fits(online_lobby_gate::kPacketSize));
    CHECK(online_wire::Fits(online_reward::parts::kSize));
    CHECK(online_wire::Fits(online_runcard::kPacketSize));
    CHECK(online_wire::Fits(online_selection::kPacketSize));
    CHECK(online_wire::Fits(online_specials::kPacketSize));
    CHECK(online_wire::Fits(online_stuck::kPacketSize));
    CHECK(online_wire::Fits(online_supply::kPacketSize));
    CHECK(online_wire::Fits(online_nemesis::kPacketSize));
    CHECK(online_wire::Fits(rmre5::droneview::kPacketSize));
    CHECK_FALSE(online_wire::Fits(online_reward::kPacketSize));  // the whole reward: only ever in parts
    CHECK(online_wire::Fits(742));
    CHECK_FALSE(online_wire::Fits(743));
    CHECK_FALSE(online_wire::Fits(0));
}

TEST_CASE("Online messages: the whole reward stops RE5's queue until it drops the partner; its parts pass", "[online][online_wire]") {
    for (const std::size_t datagram : {std::size_t{0x300}, std::size_t{0x400}}) {
        CAPTURE(datagram);
        Link whole;
        whole.datagram = datagram;
        int second = 0;
        for (; second < 60 && !whole.dropped; ++second) {  // the guest's ResultsReady each second, the arena's own beside it
            whole.Push(online_reward::kPacketSize);
            whole.Push(netprobe::arena_wire::kPacketSize);
            for (int i = 0; i < 30; ++i) whole.Datagram();
        }
        CHECK(whole.dropped);
        CHECK(whole.arrived.empty());  // not even what came after it
        CHECK(second < 10);

        Link parts;
        parts.datagram = datagram;
        for (second = 0; second < 60; ++second) {
            for (std::size_t i = 0; i < online_reward::parts::kMost; ++i) parts.Push(online_reward::parts::kSize);
            parts.Push(netprobe::arena_wire::kPacketSize);
            for (int i = 0; i < 4; ++i) parts.Datagram();  // the worst link: one datagram each 250 ms
        }
        CHECK_FALSE(parts.dropped);
        for (int i = 0; i < 4; ++i) parts.Datagram();
        CHECK(parts.used == 0);
        CHECK(parts.arrived.size() == 60 * (online_reward::parts::kMost + 1));
    }
    // 832 bytes (until 2026-12-20) passed on a measured link only.
    Link measured, fresh;
    measured.datagram = 0x400;
    measured.Push(832);
    fresh.Push(832);
    measured.Datagram();
    fresh.Datagram();
    CHECK(measured.arrived.size() == 1);
    CHECK(fresh.arrived.empty());
}

TEST_CASE("Online messages: a queue near its end takes no more of ours", "[online][online_wire]") {
    using online_wire::RoomFor;
    CHECK(RoomFor(0, 0x2000, 742));
    CHECK(RoomFor(0x2000 - 0x400 - 750, 0x2000, 742));
    CHECK_FALSE(RoomFor(0x2000 - 0x400 - 749, 0x2000, 742));
    CHECK_FALSE(RoomFor(0x2001, 0x2000, 1));
    constexpr std::size_t view = online_intermission::wire::kPacketSize, chunks = online_intermission::wire::kViewChunks;
    CHECK(RoomFor(0, 0x2000, view, chunks));  // the view always fits an empty queue
    CHECK_FALSE(RoomFor(4000, 0x2000, view, chunks));

    // Said each second without a look at the queue, as until 2026-12-21: a link of two datagrams a second drops the partner.
    Link unchecked;
    for (int second = 0; second < 120; ++second) {
        for (std::size_t i = 0; i < chunks; ++i) unchecked.Push(view);
        for (int i = 0; i < 2; ++i) unchecked.Datagram();
    }
    CHECK(unchecked.dropped);
}

TEST_CASE("Online messages: queue reservations reject arithmetic overflow", "[online][online_wire]") {
    using online_wire::Gate;
    using online_wire::RoomFor;
    constexpr std::size_t max = std::numeric_limits<std::size_t>::max();

    CHECK_FALSE(RoomFor(0, 0x2000, max));  // adding the queue header to size must not wrap to a small packet
    CHECK_FALSE(RoomFor(0, 0x2000, 1, max));  // count times the queued size must not wrap
    CHECK_FALSE(RoomFor(max, max, 1));

    Gate gate;
    CHECK_FALSE(gate.Takes(0, 0x2000, max, 2, 100));  // oversized atomic group reserves a saturated byte count
    CHECK_FALSE(gate.Takes(1, 0x2000, 1, 1, 101));    // that reservation must not wrap into free room
    CHECK(gate.Takes(0, 0x2000, 1, 1, 2101));         // stale reservation clears after the existing timeout
}

TEST_CASE("Online messages: the host's shop on good and bad links: the view comes, the arena's word too, nobody is dropped", "[online][online_wire]") {
    using online_wire::Say;
    constexpr std::size_t view = online_intermission::wire::kPacketSize, chunks = online_intermission::wire::kViewChunks;
    constexpr std::size_t arena = netprobe::arena_wire::kPacketSize, reward = online_reward::parts::kSize;
    struct Case { int slotMs, answers; std::size_t datagram; double viewWithin; };
    for (const Case link : {Case{32, 2, 0x400, 1.0}, Case{64, 3, 0x300, 2.0}, Case{125, 2, 0x300, 5.0}, Case{250, 1, 0x300, 8.0}}) {
        double slowest = 0.0, quietest[3] = {};
        // The messages' seconds start apart by chance: every tenth of one.
        for (int phase = 0; phase < 1000; phase += 100) {
            CAPTURE(link.slotMs, phase);
            Link wire;
            wire.datagram = link.datagram;
            wire.answers = link.answers;
            online_wire::Gate gate;
            online_wire::Repeat said;
            const auto say = [&](std::size_t size, std::size_t count, int tag, int ms, Say how) {
                if (!gate.Takes(wire.used, 0x2000, size, count, static_cast<std::uint32_t>(ms), how)) return false;
                for (std::size_t i = 0; i < count; ++i) wire.Push(size, tag);
                return true;
            };
            // Two minutes of shop as the host says it: the arena's snapshot (0), its readiness (1) and the handshake (2), then the
            // reward's last answers, the inventory's, the run card's, the chest's; something bought each 10 s, a new view (100+).
            int version = 0, changedAt = 0, heardAt[3] = {};
            std::size_t taken = 0;
            std::vector<int> pieces(100, 0);
            const auto each = [&](int ms, int every, int offset) { return ms % every == (phase + offset) % every; };
            for (int ms = 0; ms < 120000; ++ms) {
                if (ms % 10000 == 0) { ++version; changedAt = ms; said.Changed(); }
                if (each(ms, 1000, 0)) say(arena, 1, 0, ms, Say::Pulse);
                if (each(ms, 1000, 350)) say(arena, 1, 1, ms, Say::Pulse);
                if (each(ms, 2000, 500)) say(netprobe::wire::kPacketSize, 1, 2, ms, Say::Pulse);
                if (each(ms, 3000, 120)) { say(reward, 1, 10, ms, Say::Again); say(reward, 1, 10, ms, Say::Again); }
                if (each(ms, 1000, 700)) say(online_inventory::kPacketSize, 1, 11, ms, Say::Again);
                if (each(ms, 500, 40)) say(online_runcard::kPacketSize, 1, 12, ms, Say::Again);
                if (each(ms, 1000, 820)) say(online_chest::Packet{}.size(), 1, 13, ms, Say::Again);
                if (ms % 16 == 0 && said.Due(ms / 1000.0)) said.Said(ms / 1000.0, say(view, chunks, 100 + version, ms, Say::Again));
                if (ms % link.slotMs == 0) wire.Datagram();
                for (; taken < wire.arrived.size(); ++taken) {
                    const int tag = wire.arrived[taken].tag;
                    if (tag < 3) { quietest[tag] = std::max(quietest[tag], (ms - heardAt[tag]) / 1000.0); heardAt[tag] = ms; }
                    if (tag >= 100 && ++pieces[static_cast<std::size_t>(tag - 100)] == static_cast<int>(chunks))
                        slowest = std::max(slowest, (ms - (tag - 100 == version ? changedAt : changedAt - 10000)) / 1000.0);
                }
            }
            CHECK_FALSE(wire.dropped);
            int came = 0;
            for (int v = 1; v <= version; ++v) came += pieces[static_cast<std::size_t>(v)] >= static_cast<int>(chunks) ? 1 : 0;
            CHECK(came >= (link.slotMs < 250 ? version : version - 3));
            for (int tag = 0; tag < 3; ++tag) quietest[tag] = std::max(quietest[tag], (120000 - heardAt[tag]) / 1000.0);
        }
        CAPTURE(link.slotMs, slowest, quietest[0], quietest[1], quietest[2]);
        CHECK(slowest <= link.viewWithin);
        CHECK(quietest[0] < 5.0);   // kArenaHeartbeatMs
        CHECK(quietest[1] < 5.0);
        CHECK(quietest[2] < 12.0);  // kHeartbeatTimeoutMs
    }
}

TEST_CASE("Online messages: a waiting view is left its room, the pair's pulses wait for nobody, a last word goes in anyway", "[online][online_wire]") {
    using online_wire::Gate;
    using online_wire::Say;
    constexpr std::size_t view = online_intermission::wire::kPacketSize, chunks = online_intermission::wire::kViewChunks;
    CHECK(online_wire::kPulseShare == netprobe::arena_wire::kPacketSize + netprobe::arena_wire::kGroupPacketSize + 2 * online_wire::kQueued);
    Gate gate;
    CHECK(gate.Takes(3000, 0x2000, 464, 1, 1000));
    CHECK_FALSE(gate.Takes(3000, 0x2000, view, chunks, 1000));
    CHECK_FALSE(gate.Takes(3000, 0x2000, 464, 1, 1100));  // the view waits: its room stays free
    CHECK(gate.Takes(3000, 0x2000, 640, 1, 1100, Say::Pulse));
    CHECK(gate.Takes(3000, 0x2000, 640, 1, 1100, Say::Last));
    CHECK_FALSE(gate.Takes(3000, 0x2000, view, chunks, 2900));
    CHECK_FALSE(gate.Takes(3000, 0x2000, 464, 1, 4800));
    CHECK(gate.Takes(2000, 0x2000, view, chunks, 4850));  // it went in: nothing waits
    CHECK(gate.Takes(3000, 0x2000, 464, 1, 4850));
    CHECK_FALSE(gate.Takes(3000, 0x2000, view, chunks, 5000));
    CHECK(gate.Takes(3000, 0x2000, 464, 1, 7100));        // its sender asks no more
    // A reward's parts passing do not take a waiting view's turn away.
    CHECK_FALSE(gate.Takes(3000, 0x2000, view, chunks, 11000));
    CHECK(gate.Takes(3000, 0x2000, 524, 2, 11010));
    CHECK_FALSE(gate.Takes(3000, 0x2000, 464, 1, 11020));
    // Near the end a retryable message must still leave room for both pulses.
    CHECK(gate.Takes(5308, 0x2000, 464, 1, 20000));
    CHECK_FALSE(gate.Takes(5309, 0x2000, 464, 1, 20000));
    CHECK(gate.Takes(6508, 0x2000, 652, 1, 20000, Say::Pulse));
    CHECK_FALSE(gate.Takes(6509, 0x2000, 652, 1, 20000, Say::Pulse));
    CHECK(gate.Takes(7276, 0x2000, 652, 1, 20000, Say::Last));
    CHECK_FALSE(gate.Takes(7277, 0x2000, 652, 1, 20000, Say::Last));
}

TEST_CASE("the queue reserves readiness and an extended heartbeat together", "[online][online_wire]") {
    using online_wire::Say;
    constexpr auto ready = netprobe::arena_wire::kPacketSize, hud = netprobe::arena_wire::kGroupPacketSize;
    for (std::size_t used : {5708u, 5709u, 5776u}) {
        online_wire::Gate gate;
        const bool sent = gate.Takes(used, 8192, online_supply::kPacketSize, 1, 100, Say::Again);
        CHECK(sent == (used == 5708));
        if (sent) used += online_supply::kPacketSize + online_wire::kQueued;
        REQUIRE(gate.Takes(used, 8192, ready, 1, 101, Say::Pulse));
        used += ready + online_wire::kQueued;
        CHECK(gate.Takes(used, 8192, hud, 1, 102, Say::Pulse));
        CHECK(used + hud + online_wire::kQueued + online_wire::kGamesShare <= 8192);
    }
}

TEST_CASE("Online messages: something long goes at once after a change, then every 3 seconds", "[online][online_wire]") {
    online_wire::Repeat said;
    CHECK(said.Due(100.0));
    said.Said(100.0, false);  // no room: soon again
    CHECK_FALSE(said.Due(100.4));
    CHECK(said.Due(100.5));
    said.Said(100.5, true);
    CHECK_FALSE(said.Due(103.4));
    CHECK(said.Due(103.5));
    said.Said(103.5, true);
    CHECK_FALSE(said.Due(104.0));
    said.Changed();
    CHECK(said.Due(104.0));
}

TEST_CASE("Online reward parts: one for an answer, two for an offer, and the same packet comes out", "[online][online_wire][online_reward]") {
    using namespace online_reward::parts;
    for (const std::size_t used : {std::size_t{64}, std::size_t{508}, std::size_t{509}, std::size_t{900}, std::size_t{1016}}) {
        CAPTURE(used);
        const auto packet = Whole(used, 3);
        const auto cuts = Cut(packet);
        REQUIRE(cuts.count == (used <= 508 ? 1u : 2u));
        Joiner joiner;
        online_reward::Packet out{};
        for (std::size_t i = 0; i + 1 < cuts.count; ++i) CHECK_FALSE(joiner.Add(cuts.parts[i].data(), kSize, out));
        REQUIRE(joiner.Add(cuts.parts[cuts.count - 1].data(), kSize, out));
        CHECK(out == packet);
        CHECK(cuts.parts[0][0] == 15);
        CHECK(cuts.parts[0][2] == 6);
        // Said again (each second until it is answered): it comes out again, as the whole packet did.
        out = {};
        bool again = false;
        for (std::size_t i = 0; i < cuts.count; ++i) again = joiner.Add(cuts.parts[i].data(), kSize, out);
        CHECK(again);
        CHECK(out == packet);
    }
}

TEST_CASE("Online reward parts: out of order, twice, cut short by another packet, and damaged", "[online][online_wire][online_reward]") {
    using namespace online_reward::parts;
    const auto offer = Whole(1016, 1), other = Whole(1000, 90), answer = Whole(70, 5);
    const auto a = Cut(offer), b = Cut(other), c = Cut(answer);
    online_reward::Packet out{};
    Joiner joiner;
    CHECK_FALSE(joiner.Add(a.parts[1].data(), kSize, out));
    CHECK_FALSE(joiner.Add(a.parts[1].data(), kSize, out));  // the same one twice is still one
    REQUIRE(joiner.Add(a.parts[0].data(), kSize, out));
    CHECK(out == offer);
    // Half of one packet, then another: never a mix of the two, and the first starts over.
    CHECK_FALSE(joiner.Add(a.parts[0].data(), kSize, out));
    CHECK_FALSE(joiner.Add(b.parts[1].data(), kSize, out));
    REQUIRE(joiner.Add(b.parts[0].data(), kSize, out));
    CHECK(out == other);
    CHECK_FALSE(joiner.Add(a.parts[0].data(), kSize, out));
    REQUIRE(joiner.Add(c.parts[0].data(), kSize, out));  // a short one after half an offer: its end is zero, not the offer's
    CHECK(out == answer);
    // Damaged or foreign ones: nothing comes out.
    auto bad = c.parts[0];
    bad[40] ^= 1;
    CHECK_FALSE(joiner.Add(bad.data(), kSize, out));
    for (const std::size_t at : {0, 2, 3, 4, 7, 14, 15}) {
        CAPTURE(at);
        bad = c.parts[0];
        bad[static_cast<std::size_t>(at)] ^= 0x40;
        CHECK_FALSE(joiner.Add(bad.data(), kSize, out));
    }
    bad = c.parts[0];
    bad[13] = 3;
    CHECK_FALSE(joiner.Add(bad.data(), kSize, out));
    bad[13] = 0;
    CHECK_FALSE(joiner.Add(bad.data(), kSize, out));
    bad = c.parts[0];
    bad[12] = 1;
    CHECK_FALSE(joiner.Add(bad.data(), kSize, out));
    CHECK_FALSE(joiner.Add(c.parts[0].data(), kSize - 1, out));
    CHECK_FALSE(joiner.Add(nullptr, kSize, out));
    REQUIRE(joiner.Add(c.parts[0].data(), kSize, out));  // and a good one after them does
    CHECK(out == answer);
}

TEST_CASE("Online reward parts: a real offer and its answers cross in them", "[online][online_wire][online_reward]") {
    using namespace online_reward;
    const Binding host{0, 1, 10, 20, 30}, guest{1, 0, 20, 10, 30};
    const std::array<Offer, kMaxChoices> offers{{{"perk", "fast_reload", "Fast Reload", std::string(120, 'd'), "Common"},
                                                 {"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""},
                                                 {"supplies", "supplies", "+50 supplies", "", ""}}};
    Host sender(host, 0);
    Guest receiver(guest, 0);
    REQUIRE(sender.Begin(55, offers, 3));
    const auto cross = [](const Message& message, parts::Joiner& joiner, std::size_t& count) {
        Packet packet{}, out{};
        REQUIRE(Encode(message, packet));
        const auto cuts = parts::Cut(packet);
        count = cuts.count;
        bool whole = false;
        for (std::size_t i = 0; i < cuts.count; ++i) whole = joiner.Add(cuts.parts[i].data(), parts::kSize, out);
        REQUIRE(whole);
        Message decoded;
        REQUIRE(Decode(out.data(), out.size(), decoded));
        return decoded;
    };
    parts::Joiner atGuest, atHost;
    std::size_t count = 0;
    const auto offered = cross(*sender.PendingOffer(), atGuest, count);
    CHECK(count == 2);
    CHECK(offered.offers == offers);
    REQUIRE(receiver.Observe(offered) == online_inventory::Decision::New);
    REQUIRE(receiver.Choose(1, 99));
    const auto choice = cross(*receiver.PendingChoice(), atHost, count);
    CHECK(count == 1);
    CHECK(sender.Inspect(choice) == online_inventory::Decision::New);
    ResultsGuest ready(guest, 0);
    REQUIRE(ready.Begin(7, 8));
    REQUIRE(ready.Pending());
    const auto results = cross(*ready.Pending(), atHost, count);  // the message the user's runs stopped at
    CHECK(count == 1);
    CHECK(results.type == Type::ResultsReady);
}


TEST_CASE("a same-map stop waits for every queued Chosen view, even after the pair save grace period", "[online][online_wire]") {
    namespace im = online_intermission;
    namespace iw = im::wire;
    const auto players = static_cast<std::uint8_t>(GENERATE(2, 3, 4));
    const std::uint8_t slow = players == 2 ? 1 : 2;
    const std::optional<im::Action> vote = im::Action{99, 2, 1, im::Kind::VoteStop, 0, 1};
    std::array<std::optional<im::View>, 4> queued;
    std::vector<iw::ViewInbox> received(players);
    std::array<online_wire::Gate, 4> gates;
    std::array<online_wire::Repeat, 4> repeats;
    const auto ready = [&] {
        for (int seat = 1; seat < players; ++seat)
            if (!im::QueuedForContinuation(vote, queued[seat], 99, 0, players, seat)) return false;
        return true;
    };
    const auto send = [&](std::uint8_t seat, std::size_t used, std::uint32_t ms) {
        const double now = ms / 1000.0;
        REQUIRE(repeats[seat].Due(now));
        const auto challenge = static_cast<std::uint64_t>(100 + seat);
        const online_inventory::Binding host{0, seat, 100, challenge, 99}, guest{seat, 0, challenge, 100, 99};
        im::View view;
        view.epoch = 99;
        view.revision = 3;
        view.players = players;
        view.recipient = players == 2 ? std::uint8_t{0} : seat;
        view.phase = im::Phase::Chosen;
        view.destination = 0;  // Public Assembly again, for the Executioner's Promise
        view.acknowledged = vote->request;
        view.receipt = im::Receipt::Accepted;
        iw::ViewPackets packets{};
        REQUIRE(iw::EncodeView(host, view, packets));
        const bool sent = gates[seat].Takes(used, 8192, iw::kPacketSize, packets.size(), ms);
        repeats[seat].Said(now, sent);
        if (!im::RecordSentView(queued[seat], view, sent)) return;
        for (const auto& packet : packets) REQUIRE(received[seat].Accept(guest, packet));
    };
    for (std::uint8_t seat = 1; seat < players; ++seat) send(seat, seat == slow ? 3000 : 0, 1000);
    CHECK_FALSE(ready());
    CHECK_FALSE(im::VotedForContinuation(vote, received[slow].Latest(), 99, 0));
    CHECK_FALSE(repeats[slow].Due(1.49));
    send(slow, 3000, 5500);
    CHECK_FALSE(ready());
    CHECK_FALSE(queued[slow]);
    queued[slow].emplace();
    queued[slow]->revision = 2;
    send(slow, 3000, 6000);
    REQUIRE(queued[slow]);
    CHECK(queued[slow]->revision == 2u);
    CHECK_FALSE(ready());
    send(slow, 0, 6500);
    REQUIRE(ready());
    for (int seat = 1; seat < players; ++seat)
        REQUIRE(im::VotedForContinuation(vote, received[seat].Latest(), 99, 0));
    CHECK_FALSE(im::QueuedForContinuation(vote, queued[slow], 98, 0, players, slow));
    CHECK_FALSE(im::QueuedForContinuation(vote, queued[slow], 99, 1, players, slow));
    if (players > 2) CHECK_FALSE(im::QueuedForContinuation(vote, queued[slow], 99, 0, players, 1));
    queued[slow]->acknowledged++;
    CHECK_FALSE(ready());
}
