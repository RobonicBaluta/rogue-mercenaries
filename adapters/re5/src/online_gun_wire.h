#pragma once

// Guns as solo shows them, online (desk next-things-for-online, the "Online: the next batch" workshop's G, 2026-12-28). The host's
// run holds both seats' guns; the guest's PC keeps no copy of them, so it painted no element's colours on any gun, its own or the
// host's. And what the host's run decides about the enemies (an Explosive kill's blast, Plague's death cloud) happened on the
// host's screen alone. This message (protocol 33, "RMW1", bound to the session and the arena as the supply crates' are,
// online_supply.h) carries both: each seat's element guns (the base gun's game item, the element, evolved), and the last few
// blasts and clouds the host's run set off (a number each, where, how long ago). A state, not a stream: the host sends it at
// once when the guns change or a blast goes off, else once a second; a lost one is made good by the next, and an event counts
// by its number. Only the host sends it. No engine, no transport.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "online_inventory_codec.h"
#include "rm/content.h"
#include "rm/weapons.h"

namespace rmre5::online_gunwire {

inline constexpr std::uint16_t kProtocol = 33;
inline constexpr std::size_t kPacketSize = 240;
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

inline constexpr std::size_t kMaxGuns = 10;     // a seat's element guns (the grid's nine and one in hand changing)
inline constexpr std::size_t kMaxEvents = 6;    // the last blasts and clouds
inline constexpr std::uint8_t kElementKinds = 5;  // rm::kAllElements
inline constexpr std::uint8_t kEventFresh = 30;   // tenths of a second: an older event is not played on the guest's PC

inline constexpr std::uint8_t kMaxLevel = 127;  // a gun's level as the flags byte carries it (bits 1..7)

/// One element gun of a seat: its base gun's game item (0x01NN), its first element (rm::Element), evolved, and its level in the
/// host's run (0 not said; an element flamethrower's stream is as long as its level's reach on both PCs, flame_streams.h).
struct Gun {
    std::uint16_t item = 0;
    std::uint8_t element = 0;
    bool evolved = false;
    std::uint8_t level = 0;
    bool operator==(const Gun&) const = default;
};

/// What the host's run set off on its enemies that the guest's PC shows too.
enum class EventKind : std::uint8_t { None, Cloud, Blast };
/// What set a blast off: an Explosive kill (Chain Reaction's too), or a Thunderclap's bomblet landing (the mod's own: the
/// launcher's, a mine's and a thrown grenade's blasts are the game's and show on both PCs already).
enum class BlastFrom : std::uint8_t { Explosive, Bomblet };
struct Event {
    std::uint16_t serial = 0;  // the run's own count, never 0 (65535 is followed by 1)
    EventKind kind = EventKind::None;
    std::uint16_t enemy = 0;   // the dead enemy's network id (a cloud's; 0 none)
    std::uint8_t tenths = 0;   // how long ago, as the host sent it
    std::array<float, 3> at{};
    std::uint8_t reach = 0;                 // a blast's reach on the host, decimetres (0 unknown; a cloud's 0)
    BlastFrom from = BlastFrom::Explosive;  // a blast's (a cloud's Explosive)
    bool operator==(const Event&) const = default;
};

/// A blast's reach in metres as the wire carries it (decimetres, 0..25.5 m).
inline std::uint8_t ReachTenths(double metres) {
    if (!(metres > 0.0)) return 0;
    return static_cast<std::uint8_t>(std::clamp(std::lround(metres * 10.0), 0L, 255L));
}

struct Message {
    std::uint64_t epoch = 0;     // the arena's
    std::uint32_t sequence = 0;  // newer replaces older
    bool fromHost = true;        // only the host's run sends it
    std::array<std::array<Gun, kMaxGuns>, 2> guns{};  // seat 0 the host's player, 1 the guest's
    std::array<std::uint8_t, 2> gunCount{};
    std::array<Event, kMaxEvents> events{};           // oldest first
    std::uint8_t eventCount = 0;
    bool operator==(const Message&) const = default;
};

/// The next serial: never 0, which means none.
inline std::uint16_t NextSerial(std::uint16_t serial) { return serial == 0xFFFF ? 1 : static_cast<std::uint16_t>(serial + 1); }

namespace detail {
inline bool Finite(const std::array<float, 3>& v) {
    return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x) && std::fabs(x) < 1.0e7f; });
}
inline std::uint32_t Bits(float v) {
    std::uint32_t b = 0;
    std::memcpy(&b, &v, sizeof(b));
    return b;
}
inline float Float(std::uint32_t b) {
    float v = 0.0f;
    std::memcpy(&v, &b, sizeof(v));
    return v;
}
}  // namespace detail

inline bool Valid(const Gun& g) { return g.item >= 0x0100 && g.item <= 0x01FF && g.element < kElementKinds && g.level <= kMaxLevel; }
inline bool Valid(const Event& e) {
    return e.serial != 0 && (e.kind == EventKind::Cloud || e.kind == EventKind::Blast) && detail::Finite(e.at) &&
           (e.kind == EventKind::Cloud || e.enemy == 0) && e.from <= BlastFrom::Bomblet &&
           (e.kind == EventKind::Blast || (e.reach == 0 && e.from == BlastFrom::Explosive));
}

inline bool Valid(const Message& m) {
    if (!m.epoch || !m.sequence || !m.fromHost || m.eventCount > kMaxEvents) return false;
    for (std::size_t seat = 0; seat < 2; ++seat) {
        if (m.gunCount[seat] > kMaxGuns) return false;
        for (std::size_t i = 0; i < kMaxGuns; ++i) {
            const Gun& g = m.guns[seat][i];
            if (i < m.gunCount[seat] ? !Valid(g) : !(g == Gun{})) return false;
        }
    }
    for (std::size_t i = 0; i < kMaxEvents; ++i) {
        const Event& e = m.events[i];
        if (i < m.eventCount ? !Valid(e) : !(e == Event{})) return false;
    }
    return true;
}

/// The wire: 15, the slot, protocol 33, 0, "RMW1", the two challenges, the arena's epoch, the sequence; the direction (1, the
/// host's: nothing else is sent), the host's gun count, the guest's, the event count; each seat's ten guns (40-79 the host's,
/// 80-119 the guest's: item 2, element, flags: bit 0 evolved, bits 1..7 its level); six events (120-239, 20 each: serial 2, kind, tenths, enemy 2, a
/// blast's reach in decimetres, what set it off (0 an Explosive kill, 1 a bomblet),
/// where 12). Every other byte is 0 (Decode encodes again and compares).
inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'W'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = 1;
    p[37] = m.gunCount[0];
    p[38] = m.gunCount[1];
    p[39] = m.eventCount;
    for (std::size_t seat = 0; seat < 2; ++seat) {
        for (std::size_t i = 0; i < m.gunCount[seat]; ++i) {
            const Gun& g = m.guns[seat][i];
            std::uint8_t* at = p.data() + 40 + seat * 40 + i * 4;
            at[0] = static_cast<std::uint8_t>(g.item & 0xFFu);
            at[1] = static_cast<std::uint8_t>(g.item >> 8);
            at[2] = g.element;
            at[3] = static_cast<std::uint8_t>((g.evolved ? 1 : 0) | (g.level << 1));
        }
    }
    for (std::size_t i = 0; i < m.eventCount; ++i) {
        const Event& e = m.events[i];
        std::uint8_t* at = p.data() + 120 + i * 20;
        at[0] = static_cast<std::uint8_t>(e.serial & 0xFFu);
        at[1] = static_cast<std::uint8_t>(e.serial >> 8);
        at[2] = static_cast<std::uint8_t>(e.kind);
        at[3] = e.tenths;
        at[4] = static_cast<std::uint8_t>(e.enemy & 0xFFu);
        at[5] = static_cast<std::uint8_t>(e.enemy >> 8);
        at[6] = e.reach;
        at[7] = static_cast<std::uint8_t>(e.from);
        for (std::size_t k = 0; k < 3; ++k) Write32(at + 8 + k * 4, detail::Bits(e.at[k]));
    }
    return true;
}

/// Decoded with this machine's binding, then encoded again as the peer would have: the envelope, the direction and every
/// unused byte must match. A message that is not the host's is refused.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    using namespace online_inventory;
    if (p[36] != 1 || p[37] > kMaxGuns || p[38] > kMaxGuns || p[39] > kMaxEvents) return false;
    Message m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = true;
    m.gunCount = {p[37], p[38]};
    m.eventCount = p[39];
    for (std::size_t seat = 0; seat < 2; ++seat) {
        for (std::size_t i = 0; i < m.gunCount[seat]; ++i) {
            const std::uint8_t* at = p.data() + 40 + seat * 40 + i * 4;
            Gun& g = m.guns[seat][i];
            g.item = static_cast<std::uint16_t>(at[0] | (at[1] << 8));
            g.element = at[2];
            g.evolved = (at[3] & 1) != 0;
            g.level = static_cast<std::uint8_t>(at[3] >> 1);
        }
    }
    for (std::size_t i = 0; i < m.eventCount; ++i) {
        const std::uint8_t* at = p.data() + 120 + i * 20;
        Event& e = m.events[i];
        e.serial = static_cast<std::uint16_t>(at[0] | (at[1] << 8));
        if (at[2] > static_cast<std::uint8_t>(EventKind::Blast)) return false;
        e.kind = static_cast<EventKind>(at[2]);
        e.tenths = at[3];
        e.enemy = static_cast<std::uint16_t>(at[4] | (at[5] << 8));
        e.reach = at[6];
        if (at[7] > static_cast<std::uint8_t>(BlastFrom::Bomblet)) return false;
        e.from = static_cast<BlastFrom>(at[7]);
        for (std::size_t k = 0; k < 3; ++k) e.at[k] = detail::Float(Read32(at + 8 + k * 4));
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The guest's side: the host's newest message of this arena (an older or a repeated one changes nothing).
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;
    Message latest{};
    bool Accept(const Message& m) {
        if (!Valid(m)) return false;
        if (m.epoch != epoch) {
            *this = {};
            epoch = m.epoch;
        } else if (m.sequence <= sequence) {
            return m.sequence == sequence && m == latest;
        }
        sequence = m.sequence;
        latest = m;
        return true;
    }
};

// ---- the host's side ---------------------------------------------------------------------------------------------------------

/// A seat's element guns as solo's UpdateGunLooks takes them: each gun with an element (its first) whose base has a game item,
/// in the run's order, with its level (1..kMaxLevel); more than the wire carries are left out (`left` counts them).
inline std::vector<Gun> SeatGuns(const rm::Content& content, const std::vector<rm::WeaponInstance>& weapons, int* left = nullptr) {
    std::vector<Gun> out;
    for (const rm::WeaponInstance& w : weapons) {
        if (w.elements.empty()) continue;
        const rm::WeaponBaseDef* def = content.FindWeapon(w.base_id);
        if (def == nullptr || def->game_item < 0x0100 || def->game_item > 0x01FF) continue;
        const auto element = static_cast<std::uint8_t>(w.elements.front());
        if (element >= kElementKinds) continue;
        if (out.size() >= kMaxGuns) {
            if (left) ++*left;
            continue;
        }
        const int level = std::clamp(w.level, 1, static_cast<int>(kMaxLevel));
        out.push_back({static_cast<std::uint16_t>(def->game_item), element, w.element_evolved, static_cast<std::uint8_t>(level)});
    }
    return out;
}

/// The guns into the message's seat.
inline void PutGuns(Message& m, int seat, const std::vector<Gun>& guns) {
    if (seat < 0 || seat > 1) return;
    auto& list = m.guns[static_cast<std::size_t>(seat)];
    list = {};
    const std::size_t n = std::min(guns.size(), kMaxGuns);
    for (std::size_t i = 0; i < n; ++i) list[i] = guns[i];
    m.gunCount[static_cast<std::size_t>(seat)] = static_cast<std::uint8_t>(n);
}

/// A seat's guns out of a message.
inline std::vector<Gun> GunsOf(const Message& m, int seat) {
    if (seat < 0 || seat > 1) return {};
    const auto& list = m.guns[static_cast<std::size_t>(seat)];
    const std::size_t n = std::min<std::size_t>(m.gunCount[static_cast<std::size_t>(seat)], kMaxGuns);
    return {list.begin(), list.begin() + static_cast<std::ptrdiff_t>(n)};
}

/// The guns whose looks a PC paints: its own player's first (a picture two guns share shows the first's), then the partner's.
inline std::vector<Gun> LooksFor(int localSeat, const std::array<std::vector<Gun>, 2>& seats) {
    const int own = localSeat == 1 ? 1 : 0;
    std::vector<Gun> out = seats[static_cast<std::size_t>(own)];
    out.insert(out.end(), seats[static_cast<std::size_t>(1 - own)].begin(), seats[static_cast<std::size_t>(1 - own)].end());
    return out;
}

/// The host's last events, each with when it happened (its own clock, seconds), how long ago in tenths; those past kEventFresh
/// are no longer sent. A message carries six: every one not sent yet first (oldest first; the rest wait for the next message,
/// a quarter second later), then the newest ones sent already again (a lost message's). A burst of more than six in one
/// quarter second (a Chain Reaction in a crowd with its bomblets) reaches the guest whole (second read, 2026-12-28).
class Events {
public:
    static constexpr std::size_t kKept = 32;  // the guest's Played remembers as many serials

    std::uint16_t Add(EventKind kind, std::uint16_t enemy, const std::array<float, 3>& at, double now, std::uint8_t reach = 0,
                      BlastFrom from = BlastFrom::Explosive) {
        serial_ = NextSerial(serial_);
        Event e;
        e.serial = serial_;
        e.kind = kind;
        e.enemy = kind == EventKind::Cloud ? enemy : 0;
        e.at = at;
        e.reach = kind == EventKind::Blast ? reach : 0;
        e.from = kind == EventKind::Blast && from <= BlastFrom::Bomblet ? from : BlastFrom::Explosive;
        list_.push_back({e, now, false});
        while (list_.size() > kKept) list_.pop_front();
        return serial_;
    }
    void Put(Message& m, double now) const {
        m.events = {};
        m.eventCount = 0;
        std::vector<const Entry*> pick;
        for (const Entry& x : list_)
            if (!x.sent && Fresh(x, now) && pick.size() < kMaxEvents) pick.push_back(&x);
        for (auto it = list_.rbegin(); it != list_.rend() && pick.size() < kMaxEvents; ++it)
            if (it->sent && Fresh(*it, now)) pick.push_back(&*it);
        std::stable_sort(pick.begin(), pick.end(), [](const Entry* a, const Entry* b) { return a->when < b->when; });  // oldest first
        for (const Entry* x : pick) {
            Event out = x->event;
            out.tenths = static_cast<std::uint8_t>(std::clamp(std::lround((now - x->when) * 10.0), 0L, static_cast<long>(kEventFresh)));
            m.events[m.eventCount++] = out;
        }
    }
    // `m` went out: its events are sent.
    void Sent(const Message& m) {
        for (Entry& x : list_)
            for (std::size_t i = 0; i < m.eventCount && i < kMaxEvents; ++i)
                if (m.events[i].serial == x.event.serial) x.sent = true;
    }
    // A fresh event not sent yet: the next message is due.
    [[nodiscard]] bool Unsent(double now) const {
        return std::any_of(list_.begin(), list_.end(), [&](const Entry& x) { return !x.sent && Fresh(x, now); });
    }
    [[nodiscard]] std::uint16_t Last() const { return serial_; }

private:
    struct Entry {
        Event event;
        double when = 0.0;
        bool sent = false;
    };
    static bool Fresh(const Entry& x, double now) {
        const double ago = now - x.when;
        return ago >= 0.0 && ago * 10.0 <= kEventFresh && detail::Finite(x.event.at);
    }
    std::uint16_t serial_ = 0;
    std::deque<Entry> list_;
};

// ---- the guest's side --------------------------------------------------------------------------------------------------------

/// The events the guest's PC has not played yet, oldest first: each once (by its number), and none older than kEventFresh.
class Played {
public:
    std::vector<Event> Fresh(const Message& m) {
        std::vector<Event> out;
        for (std::size_t i = 0; i < m.eventCount && i < kMaxEvents; ++i) {
            const Event& e = m.events[i];
            if (!Valid(e) || std::find(seen_.begin(), seen_.end(), e.serial) != seen_.end()) continue;
            seen_.push_back(e.serial);
            while (seen_.size() > 32) seen_.pop_front();
            if (e.tenths <= kEventFresh) out.push_back(e);
        }
        return out;
    }

private:
    std::deque<std::uint16_t> seen_;
};

// ---- the packs each PC has (the lobby's member data) ---------------------------------------------------------------------------

/// Each PC tells the lobby which pack guns it can show (desk next-things-for-online, G, 2026-12-28: "by each player's own packs"):
/// "P1:" and the pack uniques (weapons.json "named" with needs_mod) whose weapon mod its mods folder has, by id, comma-separated
/// ("P1:" none). The host offers a pack gun only to a seat whose own PC has its pack (rm::OnlineSeatContext::installed_named); the
/// partner's PC without it shows the base gun's look. An older build publishes nothing: no pack gun for that seat.
inline constexpr std::size_t kPacksLimit = 600;  // the member data's length read
inline constexpr std::size_t kMaxPacks = 40;
inline constexpr std::size_t kMaxPackId = 40;

inline bool PackId(std::string_view id) {
    return !id.empty() && id.size() <= kMaxPackId &&
           std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

/// This PC's word; ids that could not be read back are left out, and those past the limit.
inline std::string EncodePacks(const rm::StringSet& ids) {
    std::string s = "P1:";
    std::size_t n = 0;
    for (const std::string& id : ids) {
        if (!PackId(id) || n >= kMaxPacks || s.size() + id.size() + 1 > kPacksLimit) continue;
        if (n++) s += ',';
        s += id;
    }
    return s;
}

/// The partner's word: nullopt when it is not one (empty: an older build, or none published).
inline std::optional<rm::StringSet> DecodePacks(std::string_view text) {
    if (text.size() > kPacksLimit || text.substr(0, 3) != "P1:") return std::nullopt;
    rm::StringSet out;
    std::string_view rest = text.substr(3);
    while (!rest.empty()) {
        const std::size_t comma = rest.find(',');
        const std::string_view id = rest.substr(0, comma);
        if (!PackId(id) || out.size() >= kMaxPacks) return std::nullopt;
        out.emplace(id);
        if (comma == std::string_view::npos) break;
        rest = rest.substr(comma + 1);
        if (rest.empty()) return std::nullopt;  // "a,": a cut word
    }
    return out;
}

/// The pack uniques among `ids` this PC's content knows (a seat's packs as the host takes them).
inline rm::StringSet KnownPacks(const rm::Content& content, const rm::StringSet& ids) {
    rm::StringSet out;
    for (const rm::NamedWeaponDef& n : content.named_weapons())
        if (n.needs_mod && !n.custom && ids.count(n.id)) out.insert(n.id);
    return out;
}

}  // namespace rmre5::online_gunwire
