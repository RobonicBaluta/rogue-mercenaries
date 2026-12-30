#pragma once

// The RUN card and the STUCK? card online (the user's picks in the Online: What's Next workshop, 2026-12-09: q-wayout
// "next", N2 "agree": "MOVE ME works for each player alone, since it only moves you. END THIS ARENA and SAVE AND LEAVE ask
// the partner with a card on their screen: HOLD A TO AGREE. STUCK? shows on both screens."). From the page's picture: the
// asker's row reads "ASKED · WAITING FOR <partner>"; the partner's card "<NAME> WANTS TO END THE ARENA" (or "... TO SAVE AND
// LEAVE"), "The kills pay, no clear bonus, a C. N s to answer.", a bar, "A HOLD TO AGREE · B NO". No answer in 20 s: nothing
// happens, and the asker is told.
//
// The host keeps the team's one question (Agreement, inside HostDesk) and carries out what both agreed on; the guest sends
// its asks and answers (GuestRequest, from GuestDesk) and shows the host's view (HostView). Both directions ride one message
// ("RMK1", protocol 20), sent about three times a second while an online arena runs: a state, not a stream, so a lost or a
// repeated message changes nothing. Bound to the arena's session as the chest and specials messages are; cooperating peers,
// not authentication. No transport or game effects here.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "online_inventory_codec.h"
#include "online_save_mark.h"

namespace rmre5::online_runcard {

// ---- The question -------------------------------------------------------------------------------------------------------

// Do not publish NextArena until every machine can resume at that point. A guest keeps its previous
// part until it sees NextArena, so a failed group save can still resume the previous reward.
inline int CommonSaveMark(const std::array<int, 3>& marks, int peers) {
    if (peers < 1 || peers > 3) return 0;
    for (int p = 1; p < peers; ++p)
        if (marks[p] != marks[0]) return 0;
    return marks[0];
}
enum class SaveStep { Wait, WriteHost, Ready, Stop };
inline SaveStep GroupSaveStep(int next, int guests, int host, bool queued, double seconds) {
    if (next > 0 && guests == next && host == next) return SaveStep::Ready;
    if (seconds >= 18.0) return SaveStep::Stop;
    if (next > 0 && guests == next && !queued) return SaveStep::WriteHost;
    return SaveStep::Wait;
}

enum class Kind : std::uint8_t { None = 0, EndArena = 1, SaveAndLeave = 2 };
// Where the team's question is: Waiting for the partner, then Agreed, Refused (B), TimedOut (20 s), PartnerLeft (the link or
// the stage went) or ArenaOver (the arena ended by itself first).
enum class Status : std::uint8_t { None = 0, Waiting = 1, Agreed = 2, Refused = 3, TimedOut = 4, PartnerLeft = 5, ArenaOver = 6 };
// What an ask came to: Opened (the partner's card shows), Joined (the partner had asked the same: both agree), Busy (another
// question waits), Locked (not open now: END THIS ARENA's minute, or a run that cannot be kept), Already (this player's own
// question waits already).
enum class Taken : std::uint8_t { None = 0, Opened = 1, Joined = 2, Busy = 3, Locked = 4, Already = 5 };

inline constexpr double kAnswerSeconds = 20.0;     // the partner's time to answer
inline constexpr double kAgreeHoldSeconds = 1.0;   // A held this long agrees (a tap does nothing)
inline constexpr double kLeaveGraceSeconds = 1.5;  // SAVE AND LEAVE agreed: the host waits this long for the guest to see it
inline constexpr std::uint16_t kMaxLeftTenths = 200;
inline constexpr std::uint8_t kMaxEndWait = 60;

struct Question {
    std::uint16_t serial = 0;  // 0: no question yet this arena
    Kind kind = Kind::None;
    std::uint8_t asker = 0;    // the seat that asked: 0 the host's player, 1 the guest's
    Status status = Status::None;
    double askedAt = 0.0;
    std::uint8_t refusedBy = 0;  // group only, run seat plus one
    std::uint8_t yes = 0;
};

/// The host's: the team's one question at a time.
class Agreement {
public:
    void SetPlayers(int players) {
        if (!ask_.serial && players >= 2 && players <= 4) players_ = players;
    }
    int Players() const { return players_; }
    /// `seat` asks for `kind`; `allowed`: it may be asked now (END THIS ARENA's minute with no kill or the STUCK? card; SAVE
    /// AND LEAVE with both runs keepable). A second ask while one waits: the other player asking the same is their agreement;
    /// anything else waits its turn (Busy), and the same player's own again changes nothing.
    Taken Ask(int seat, Kind kind, double now, bool allowed) {
        if ((seat < 0 || seat >= players_) || (kind != Kind::EndArena && kind != Kind::SaveAndLeave)) return Taken::None;
        if (players_ > 2 && ask_.status == Status::Agreed) return Taken::Busy;
        if (ask_.status == Status::Waiting) {
            if (ask_.asker == seat) return ask_.kind == kind ? Taken::Already : Taken::Busy;
            if (ask_.kind != kind) return Taken::Busy;
            if (now - ask_.askedAt >= kAnswerSeconds) return Taken::Busy;
            if (accepted_ & (1u << seat)) return Taken::Already;
            Accept(seat);
            return Taken::Joined;
        }
        if (!allowed) return Taken::Locked;
        ask_.serial = static_cast<std::uint16_t>(ask_.serial == UINT16_MAX ? 1 : ask_.serial + 1);
        ask_.kind = kind;
        ask_.asker = static_cast<std::uint8_t>(seat);
        ask_.status = Status::Waiting;
        ask_.askedAt = now;
        ask_.refusedBy = 0;
        accepted_ = 1u << seat;
        if (players_ > 2) ask_.yes = static_cast<std::uint8_t>(accepted_);
        return Taken::Opened;
    }
    /// `seat` answers the question `serial` (its partner's). True when that settled it.
    bool Answer(int seat, std::uint16_t serial, bool agree, double now) {
        if (ask_.status != Status::Waiting || serial != ask_.serial || seat == ask_.asker || (seat < 0 || seat >= players_) ||
            now - ask_.askedAt >= kAnswerSeconds) return false;
        if (accepted_ & (1u << seat)) return false;
        if (agree) Accept(seat);
        else {
            if (players_ > 2) ask_.refusedBy = static_cast<std::uint8_t>(seat + 1);
            Settle(Status::Refused);
        }
        return ask_.status != Status::Waiting;
    }
    /// The 20 s: a question nobody answered goes, nothing done. True when it did now.
    bool Tick(double now) {
        if (ask_.status != Status::Waiting || now - ask_.askedAt < kAnswerSeconds) return false;
        Settle(Status::TimedOut);
        return true;
    }
    /// The partner (or the arena) went while a question waited: it goes, nothing done. True when one waited.
    bool End(Status why) {
        if (ask_.status != Status::Waiting || (why != Status::PartnerLeft && why != Status::ArenaOver)) return false;
        Settle(why);
        return true;
    }
    /// The question both agreed on, once: the host carries it out (Kind::None otherwise).
    Kind TakeAgreed() {
        const Kind k = agreed_;
        agreed_ = Kind::None;
        return k;
    }
    const Question& ask() const { return ask_; }
    bool WaitingForTeam(int seat) const {
        return ask_.status == Status::Waiting && seat >= 0 && seat < players_ && (accepted_ & (1u << seat)) != 0;
    }
    /// Seconds the partner still has (0 when nothing waits).
    double Left(double now) const {
        return ask_.status == Status::Waiting ? std::clamp(kAnswerSeconds - (now - ask_.askedAt), 0.0, kAnswerSeconds) : 0.0;
    }

private:
    int players_ = 2;
    unsigned accepted_ = 0;
    void Accept(int seat) {
        accepted_ |= 1u << seat;
        if (players_ > 2) ask_.yes = static_cast<std::uint8_t>(accepted_);
        if (accepted_ == (1u << players_) - 1) Settle(Status::Agreed);
    }
    void Settle(Status s) {
        ask_.status = s;
        if (s == Status::Agreed) agreed_ = ask_.kind;
    }
    Question ask_;
    Kind agreed_ = Kind::None;
};

// ---- The messages -------------------------------------------------------------------------------------------------------

// MOVE ME's spot, told to the partner so its machine can check the move holds there (the log: online run card).
struct MoveNote {
    std::uint8_t serial = 0;  // 0: none yet this arena
    std::array<float, 3> at{};
    bool operator==(const MoveNote&) const = default;
};

// Host -> guest: the team's question as the host keeps it, END THIS ARENA's lock (the team's kills), the STUCK? card (the
// host's watch of the team), and what the guest's newest ask came to.
struct HostView {
    std::uint16_t serial = 0;
    Kind kind = Kind::None;
    std::uint8_t asker = 0;
    Status status = Status::None;
    std::uint16_t leftTenths = 0;  // a waiting question's time to answer, tenths of a second
    std::uint8_t endWait = 0;      // seconds until END THIS ARENA opens (0: open)
    std::uint8_t stuck = 0;        // 0 no card, 1 nothing has happened for 90 s, 2 the boss untouched 2 minutes
    std::uint8_t stuckSerial = 0;  // one more each time the card comes
    std::uint32_t guestAsk = 0;    // the guest's newest ask the host took
    Taken taken = Taken::None;     // ... and what it came to
    // Groups can keep waiting after an individual guest agreed. These fields describe
    // this question, independent of the receipt for the guest's last request.
    std::uint8_t players = 2;
    bool accepted = false;  // this recipient has already voted yes
    std::uint8_t refusedBy = 0;  // one-based run seat on a group veto
    std::uint8_t initiator = 0, yes = 0;  // one-based run seat, then mask
    bool operator==(const HostView&) const = default;
};

// Guest -> host: its newest ask and its answer to the host's question.
struct GuestRequest {
    std::uint32_t ask = 0;          // rising from 1 (0: none yet this arena)
    Kind askKind = Kind::None;
    bool viaStuck = false;          // the STUCK? card's X: END THIS ARENA without its minute
    std::uint16_t answer = 0;       // the host's question it answers (0: none)
    bool agree = false;
    std::uint16_t seen = 0;         // the newest settled question it has seen (SAVE AND LEAVE: the host waits for it)
    bool operator==(const GuestRequest&) const = default;
};

struct Message {
    std::uint64_t epoch = 0;
    std::uint32_t sequence = 0;  // rising per sender and arena
    bool fromHost = false;
    // The arena CONTINUE ONLINE RUN starts on this machine's save of the run (0: none). SAVE AND LEAVE needs both machines'
    // the same; between arenas on one map the guest's comes first, and the host saves its own once it is in.
    std::uint16_t kept = 0;
    MoveNote move;
    HostView host;               // fromHost
    GuestRequest guest;          // !fromHost
    bool operator==(const Message&) const = default;
};

inline constexpr std::uint16_t kProtocol = 20;
inline constexpr std::size_t kPacketSize = 80;
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

inline bool Valid(const MoveNote& n) {
    if (!n.serial) return n.at == std::array<float, 3>{};
    return std::all_of(n.at.begin(), n.at.end(), [](float v) { return std::isfinite(v) && std::fabs(v) < 1.0e7f; });
}
inline bool Valid(const HostView& v) {
    if (v.kind > Kind::SaveAndLeave || v.status > Status::ArenaOver || v.asker > 1 || v.endWait > kMaxEndWait || v.stuck > 2 ||
        v.taken > Taken::Already || v.leftTenths > kMaxLeftTenths) return false;
    if ((v.serial == 0) != (v.kind == Kind::None) || (v.serial == 0) != (v.status == Status::None)) return false;
    if (v.status != Status::Waiting && v.leftTenths) return false;
    if (v.serial == 0 && v.asker) return false;
    if (v.players < 2 || v.players > 4 || (v.players == 2 && (v.accepted || v.refusedBy))) return false;
    if (v.players > 2 && v.serial) {
        if (!v.initiator || v.initiator > v.players || v.yes >= (1u << v.players) || !(v.yes & (1u << (v.initiator - 1)))) return false;
        if ((v.status == Status::Agreed) != (v.yes == (1u << v.players) - 1)) return false;
        if (v.refusedBy && v.refusedBy <= v.players && (v.yes & (1u << (v.refusedBy - 1)))) return false;
    } else if (v.initiator || v.yes) return false;
    if (v.accepted && v.status != Status::Waiting) return false;
    if (v.players > 2 && v.asker && v.status == Status::Waiting && !v.accepted) return false;
    if (v.refusedBy > v.players || (v.refusedBy != 0) != (v.players > 2 && v.status == Status::Refused)) return false;
    return (v.guestAsk == 0) == (v.taken == Taken::None);
}
inline bool Valid(const GuestRequest& r) {
    if (r.askKind > Kind::SaveAndLeave || (r.ask == 0) != (r.askKind == Kind::None)) return false;
    if (r.viaStuck && r.askKind != Kind::EndArena) return false;
    return r.answer != 0 || !r.agree;
}
inline bool Valid(const Message& m) {
    if (!m.epoch || !m.sequence || !Valid(m.move)) return false;
    return m.fromHost ? Valid(m.host) && m.guest == GuestRequest{} : Valid(m.guest) && m.host == HostView{};
}

namespace detail {
inline std::uint32_t Bits(float v) {
    std::uint32_t b = 0;
    static_assert(sizeof(b) == sizeof(v));
    std::memcpy(&b, &v, sizeof(b));
    return b;
}
inline float Float(std::uint32_t b) {
    float v = 0.0f;
    std::memcpy(&v, &b, sizeof(v));
    return v;
}
}  // namespace detail

/// The wire: 15, the slot, protocol 20, 0, "RMK1" (its version), the two challenges, the arena's epoch, the sequence; then
/// the direction (1 the host's view, 2 the guest's request), MOVE ME's serial, the kept arena, MOVE ME's spot and the
/// direction's own fields. Every other byte is 0 (Decode encodes again and compares).
inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    using namespace online_inventory;
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = static_cast<std::uint8_t>(kProtocol); p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'K'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge);
    Write64(p.data() + 16, b.peerChallenge);
    Write64(p.data() + 24, m.epoch);
    Write32(p.data() + 32, m.sequence);
    p[36] = m.fromHost ? 1 : 2;
    p[37] = m.move.serial;
    Write16(p.data() + 38, m.kept);
    for (std::size_t i = 0; i < 3; ++i) Write32(p.data() + 40 + i * 4, detail::Bits(m.move.at[i]));
    if (m.fromHost) {
        const HostView& v = m.host;
        Write16(p.data() + 52, v.serial);
        p[54] = static_cast<std::uint8_t>(v.kind);
        p[55] = v.asker;
        p[56] = static_cast<std::uint8_t>(v.status);
        p[57] = v.endWait;
        Write16(p.data() + 58, v.leftTenths);
        p[60] = v.stuck;
        p[61] = v.stuckSerial;
        Write32(p.data() + 64, v.guestAsk);
        p[68] = static_cast<std::uint8_t>(v.taken);
        if (v.players > 2) {
            p[62] = v.initiator;
            p[63] = v.yes;
            p[69] = v.players;
            p[70] = v.accepted ? 1 : 0;
            p[71] = v.refusedBy;
        }
    } else {
        const GuestRequest& r = m.guest;
        Write32(p.data() + 52, r.ask);
        p[56] = static_cast<std::uint8_t>(r.askKind);
        p[57] = r.viaStuck ? 1 : 0;
        Write16(p.data() + 58, r.answer);
        p[60] = r.answer ? (r.agree ? 1 : 2) : 0;
        Write16(p.data() + 62, r.seen);
    }
    return true;
}

/// Decoded with this machine's binding (the peer's slot and challenges, the arena's epoch), then encoded again as the peer
/// would have: the envelope, the direction and every unused byte must match.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    using namespace online_inventory;
    if (p[36] != 1 && p[36] != 2) return false;
    Message m;
    m.epoch = b.epoch;
    m.sequence = Read32(p.data() + 32);
    m.fromHost = p[36] == 1;
    m.move.serial = p[37];
    m.kept = Read16(p.data() + 38);
    for (std::size_t i = 0; i < 3; ++i) m.move.at[i] = detail::Float(Read32(p.data() + 40 + i * 4));
    if (m.fromHost) {
        HostView& v = m.host;
        v.serial = Read16(p.data() + 52);
        v.kind = static_cast<Kind>(p[54]);
        v.asker = p[55];
        v.status = static_cast<Status>(p[56]);
        v.endWait = p[57];
        v.leftTenths = Read16(p.data() + 58);
        v.stuck = p[60];
        v.stuckSerial = p[61];
        v.guestAsk = Read32(p.data() + 64);
        v.taken = static_cast<Taken>(p[68]);
        v.initiator = p[62];
        v.yes = p[63];
        if (p[69]) v.players = p[69];
        v.accepted = p[70] == 1;
        v.refusedBy = p[71];
    } else {
        GuestRequest& r = m.guest;
        r.ask = Read32(p.data() + 52);
        r.askKind = static_cast<Kind>(p[56]);
        r.viaStuck = p[57] == 1;
        r.answer = Read16(p.data() + 58);
        r.agree = p[60] == 1;
        r.seen = Read16(p.data() + 62);
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

/// The receiving side: the peer's newest message of this arena (an older or a repeated one changes nothing).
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

// ---- The two machines' desks ---------------------------------------------------------------------------------------------

/// The host's: the team's question, the guest's asks and answers taken once each, its view for the wire.
class HostDesk {
public:
    void SetPlayers(int players) { agreement_.SetPlayers(players); }
    /// The guest's request (its newest message): a new ask is taken once (its answer echoed back), an answer to the
    /// question waiting settles it. `endOpen`: END THIS ARENA's minute is over; `stuck`: the STUCK? card shows (its X asks
    /// without the minute); `saveOpen`: both machines keep the run for the same arena.
    void Take(const GuestRequest& r, double now, bool endOpen, bool stuck, bool saveOpen, int seat = 1) {
        if (seat < 1 || seat >= agreement_.Players()) return;
        auto& guest = guests_[seat - 1];
        const bool waiting = agreement_.ask().status == Status::Waiting;
        if (r.ask > guest.ask && r.askKind != Kind::None) {
            guest.ask = r.ask;
            const bool allowed = r.askKind == Kind::EndArena ? endOpen || (r.viaStuck && stuck) : saveOpen;
            guest.taken = settledAt_ == now ? Taken::Busy : agreement_.Ask(seat, r.askKind, now, allowed);
        }
        if (r.answer) agreement_.Answer(seat, r.answer, r.agree, now);
        if (waiting && agreement_.ask().status != Status::Waiting) settledAt_ = now;
        if (r.seen == agreement_.ask().serial && agreement_.ask().status != Status::Waiting) guest.seen = r.seen;
    }
    /// The host's own player asks (the RUN card, the STUCK? card's X).
    Taken AskLocal(Kind kind, double now, bool allowed) { return agreement_.Ask(0, kind, now, allowed); }
    /// The host's own player answers the guest's question.
    bool AnswerLocal(std::uint16_t serial, bool agree, double now) { return agreement_.Answer(0, serial, agree, now); }
    bool Tick(double now) { return agreement_.Tick(now); }
    bool End(Status why) { return agreement_.End(why); }
    Kind TakeAgreed() { return agreement_.TakeAgreed(); }
    const Question& ask() const { return agreement_.ask(); }
    bool WaitingForTeam() const { return agreement_.WaitingForTeam(0); }
    double Left(double now) const { return agreement_.Left(now); }
    /// The guest has seen the question `serial` settled (SAVE AND LEAVE leaves once it has).
    bool GuestSaw(std::uint16_t serial) const {
        if (!serial) return false;
        for (int p = 0; p < agreement_.Players() - 1; ++p)
            if (guests_[p].seen != serial) return false;
        return true;
    }

    HostView View(double now, int endWait, int stuck, std::uint8_t stuckSerial, int seat = 1) const {
        if (seat < 1 || seat >= agreement_.Players()) return {};
        const auto& guest = guests_[seat - 1];
        const Question& a = agreement_.ask();
        HostView v;
        v.serial = a.serial;
        v.kind = a.kind;
        // On each guest's original wire, asker 1 means "you", 0 means a teammate.
        v.asker = a.asker == seat ? 1 : 0;
        v.status = a.status;
        v.leftTenths = a.status == Status::Waiting
                           ? static_cast<std::uint16_t>(std::clamp<long>(std::lround(Left(now) * 10.0), 0, kMaxLeftTenths))
                           : 0;
        v.endWait = static_cast<std::uint8_t>(std::clamp(endWait, 0, static_cast<int>(kMaxEndWait)));
        v.stuck = static_cast<std::uint8_t>(std::clamp(stuck, 0, 2));
        v.stuckSerial = stuckSerial;
        v.guestAsk = guest.ask;
        v.taken = guest.ask ? guest.taken : Taken::None;
        v.players = static_cast<std::uint8_t>(agreement_.Players());
        v.accepted = v.players > 2 && agreement_.WaitingForTeam(seat);
        v.refusedBy = a.refusedBy;
        if (v.players > 2 && a.serial) {
            v.initiator = static_cast<std::uint8_t>(a.asker + 1);
            v.yes = a.yes;
        }
        return v;
    }

private:
    Agreement agreement_;
    struct Guest {
        std::uint32_t ask = 0;
        Taken taken = Taken::None;
        std::uint16_t seen = 0;
    };
    std::array<Guest, 3> guests_{};
    double settledAt_ = -1.0;
};

/// The guest's: its own asks and answers until the host's view has them, and the host's view as it came.
class GuestDesk {
public:
    /// The local player asks; sent until the host's view names it.
    void Ask(Kind kind, bool viaStuck) {
        request_.ask = request_.ask == UINT32_MAX ? request_.ask : request_.ask + 1;
        request_.askKind = kind;
        request_.viaStuck = viaStuck && kind == Kind::EndArena;
    }
    /// The local player answers the host's question `serial`.
    void Answer(std::uint16_t serial, bool agree) {
        if (!serial || (view_.serial == serial && !CanAnswer())) return;
        request_.answer = serial;
        request_.agree = agree;
    }
    /// The host's newest view. True when it is new.
    bool Observe(const HostView& v) {
        if (seen_ && v == view_) return false;
        view_ = v;
        seen_ = true;
        if (v.serial && v.status != Status::Waiting && v.status != Status::None)
            request_.seen = std::max(request_.seen, v.serial);
        return true;
    }
    /// The local ask the host has not named yet (it shows as asked meanwhile).
    bool AskPending() const { return request_.ask && view_.guestAsk < request_.ask; }
    // Requests can cross on the wire. Hide the vote while this guest's matching ask
    // travels, then use the current question's decision, never an old Joined receipt.
    bool WaitingForTeam() const {
        if (view_.status != Status::Waiting) return AskPending();
        return view_.asker != 0 || view_.accepted || (AskPending() && request_.askKind == view_.kind) ||
               (request_.answer == view_.serial && request_.agree);
    }
    /// The local ask's fate, once the host named it (Taken::None before).
    Taken AskTaken() const { return request_.ask && view_.guestAsk == request_.ask ? view_.taken : Taken::None; }
    bool CanAnswer() const {
        return view_.status == Status::Waiting && !WaitingForTeam() && request_.answer != view_.serial;
    }
    const GuestRequest& Request() const { return request_; }
    const HostView& View() const { return view_; }
    bool Seen() const { return seen_; }

private:
    GuestRequest request_;
    HostView view_;
    bool seen_ = false;
};

// ---- What both screens say -----------------------------------------------------------------------------------------------

/// A question as either machine sees it (the host's own Ask, or the guest's copy from the view), for the cards and the log.
struct AskView {
    std::uint16_t serial = 0;
    Kind kind = Kind::None;
    std::uint8_t asker = 0;
    Status status = Status::None;
    std::uint8_t refusedBy = 0;
    std::uint8_t initiator = 0, yes = 0;
    bool operator==(const AskView&) const = default;
    std::string Answers(int players) const {
        if (!initiator || players < 3 || players > 4) return {};
        std::string line;
        for (int i = 0; i < players; ++i) {
            if (i) line += "  ";
            line += "P" + std::to_string(i + 1);
            line += initiator == i + 1 ? " ASKED" : refusedBy == i + 1 ? " NO" : (yes & (1u << i)) ? " YES" : " ...";
        }
        return line;
    }
};
inline AskView ViewOf(const Question& a) { return {a.serial, a.kind, a.asker, a.status, a.refusedBy, static_cast<std::uint8_t>(a.yes ? a.asker + 1 : 0), a.yes}; }
inline AskView ViewOf(const HostView& v) { return {v.serial, v.kind, v.asker, v.status, v.refusedBy, v.initiator, v.yes}; }

/// A new question waits since `before`.
inline bool Opened(const AskView& before, const AskView& after) {
    return after.serial && after.serial != before.serial && after.status == Status::Waiting;
}
/// A question settled since `before` (it may have opened and settled between the two).
inline bool Settled(const AskView& before, const AskView& after) {
    return after.serial && after.status != Status::Waiting && after.status != Status::None &&
           (after.serial != before.serial || before.status == Status::Waiting);
}

/// The partner's short name for the cards: the character's first word, upper case ("Sheva Alomar" -> "SHEVA").
inline std::string ShortName(std::string_view name) {
    const auto start = name.find_first_not_of(' ');
    if (start == std::string_view::npos) return "YOUR PARTNER";
    name.remove_prefix(start);
    std::string out(name.substr(0, name.find(' ')));
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

inline const char* KindName(Kind k) {
    return k == Kind::EndArena ? "END THIS ARENA" : k == Kind::SaveAndLeave ? "SAVE AND LEAVE" : "nothing";
}
inline const char* StatusName(Status s) {
    switch (s) {
        case Status::Waiting: return "waiting";
        case Status::Agreed: return "agreed";
        case Status::Refused: return "refused";
        case Status::TimedOut: return "no answer in 20 s";
        case Status::PartnerLeft: return "the partner left";
        case Status::ArenaOver: return "the arena ended first";
        default: return "none";
    }
}
inline const char* TakenName(Taken t) {
    switch (t) {
        case Taken::Opened: return "the partner's card shows";
        case Taken::Joined: return "the partner had asked the same: agreed";
        case Taken::Busy: return "another question waits";
        case Taken::Locked: return "not open now";
        case Taken::Already: return "already asked";
        default: return "none";
    }
}

/// The partner's card's title: "SHEVA WANTS TO END THE ARENA".
inline std::string Wants(Kind kind, std::string_view who) {
    return std::string(who) + (kind == Kind::SaveAndLeave ? " WANTS TO SAVE AND LEAVE" : " WANTS TO END THE ARENA");
}
/// What agreeing does. `keptArena`: where CONTINUE ONLINE RUN goes on from (SAVE AND LEAVE; online_save_mark.h).
inline std::string WhatItDoes(Kind kind, int keptArena, int players = 2) {
    if (kind == Kind::SaveAndLeave) {
        const std::string leave = players > 2 ? "Everyone leaves. " : "Both leave; ";
        return leave + "CONTINUE ONLINE RUN " + (keptArena > 0 ? savemark::GoesOn(keptArena) : "picks the run up") + ".";
    }
    return "The kills pay, no clear bonus, a C.";
}
/// The card's line with its seconds: "The kills pay, no clear bonus, a C. 17 s to answer."
inline std::string AnswerLine(Kind kind, double left, int keptArena, int players = 2) {
    const int s = std::max(0, static_cast<int>(std::ceil(left)));
    return WhatItDoes(kind, keptArena, players) + " " + std::to_string(s) + " s to answer.";
}
/// The asker's row: "ASKED · WAITING FOR SHEVA".
inline std::string WaitingFor(std::string_view who) { return "ASKED \xC2\xB7 WAITING FOR " + std::string(who); }

/// What a settled question says on each screen (`mine`: this machine's player asked).
inline std::string Outcome(Kind kind, Status status, bool mine, std::string_view partner, int refusedBy = 0) {
    const std::string who(partner);
    const char* then = kind == Kind::SaveAndLeave ? "   SAVING AND LEAVING" : "   THE ARENA ENDS";
    switch (status) {
        case Status::Agreed: return (mine ? who + " AGREED" : std::string("YOU AGREED")) + then;
        case Status::Refused:
            if (refusedBy) return "P" + std::to_string(refusedBy) + " SAID NO";
            return mine ? who + " SAID NO" : std::string("YOU SAID NO");
        case Status::TimedOut: return mine ? who + " DID NOT ANSWER" : std::string("NOT ANSWERED: NOTHING CHANGES");
        case Status::PartnerLeft: return mine ? who + " LEFT" : std::string("THE QUESTION WENT");
        case Status::ArenaOver: return "THE ARENA ENDED FIRST";
        default: return {};
    }
}
/// A guest's ask the host could not open (said on the guest's screen).
inline std::string TakenNotice(Taken taken, std::string_view partner) {
    switch (taken) {
        case Taken::Busy: return std::string(partner) + " ASKED FIRST: ANSWER THEIR CARD";
        case Taken::Locked: return "NOT OPEN YET";
        default: return {};
    }
}

// ---- The STUCK? card and the holds on each machine -------------------------------------------------------------------------

/// Each machine's own STUCK? card: it shows while the host's watch says so, until this player acted on it (a move, or the
/// ask to end), and comes again only with the next card (its serial).
class StuckSeen {
public:
    bool Show(std::uint8_t stuck, std::uint8_t serial) const { return stuck != 0 && !(acted_ && serial == actedSerial_); }
    void Acted(std::uint8_t serial) {
        acted_ = true;
        actedSerial_ = serial;
    }
    void Reset() { *this = {}; }

private:
    bool acted_ = false;
    std::uint8_t actedSerial_ = 0;
};

/// A button held to choose (A on the partner's card, Y and X on the STUCK? card): one already down when the card came counts
/// only once it is let go; then held `seconds` it fires once.
class ButtonHold {
public:
    void Arm() {
        latched_ = true;
        since_ = -1.0;
    }
    /// One frame; true once it fires.
    bool Update(bool down, double now, double seconds) {
        if (!down) {
            latched_ = false;
            since_ = -1.0;
            return false;
        }
        if (latched_) return false;
        if (since_ < 0.0) since_ = now;
        if (now - since_ < seconds) return false;
        latched_ = true;  // once: let go before it can fire again
        since_ = -1.0;
        return true;
    }
    float Progress(double now, double seconds) const {
        return since_ < 0.0 || seconds <= 0.0 ? 0.0f : static_cast<float>(std::clamp((now - since_) / seconds, 0.0, 1.0));
    }

private:
    bool latched_ = true;
    double since_ = -1.0;
};

/// A press (B on the partner's card): fires as it goes down, not while it stays down from before.
class ButtonPress {
public:
    void Arm() { latched_ = true; }
    bool Update(bool down) {
        if (!down) {
            latched_ = false;
            return false;
        }
        if (latched_) return false;
        latched_ = true;
        return true;
    }

private:
    bool latched_ = true;
};

}  // namespace rmre5::online_runcard
