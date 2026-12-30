// Guns as solo shows them, online (desk next-things-for-online, the "Online: the next batch" workshop's G, 2026-12-28;
// online_gun_wire.h, "RMW1"). Included inside rmre5 in mod.cpp before UpdateGunLooks. Every line begins "online guns:".
//  - Element colours: the host's run holds both seats' guns; its PC paints both from its session, and sends them; the guest's PC
//    paints both from the host's word (its own player's first). UpdateGunLooks hands them to gunlooks as solo's run does.
//  - Plague's death cloud and an Explosive kill's blast: the host's run sets them off on its enemies (ApplyProc, PlagueOnDeath in
//    the online kill), notes each here, and the guest's PC plays its look where it happened, once. A Thunderclap's bomblets too
//    (DriveLevelHits, the host's alone online), and each blast's reach: the guest's PC makes its own real grenade there
//    (real_blasts.h: a hand grenade with no network id and its attacks off, this PC's alone) and logs which enemies near it the
//    host's throw reached here (the game's own action message; the host logs what it sent: "thrown (Flyoff").
//    The launcher's, a mine's and a thrown grenade's own blasts are the game's and show on both PCs already: not sent.

bool RealBlast(const float at[3], int seat, const char* what, double now, bool silent = false);  // below, with the explosions
void AllowRealBlastsAgain();  // ... a new online session tries real explosions again
int FlyoffActionOf(std::uintptr_t enemy);  // below, with the elements' reactions (-1: its class has none the mod knows)

struct OnlineGunWireState {
    std::uint64_t run = 0;  // the online run's first epoch these are of
    std::array<std::vector<online_gunwire::Gun>, 2> seats;  // each seat's element guns (the host: its session's; the guest: the host's word)
    bool known = false;
    // The host's.
    online_gunwire::Events events;
    std::uint64_t sentEpoch = 0;
    std::uint32_t sequence = 0;
    double sentAt = -1.0;
    std::array<online_gunwire::Message, 3> sent{};
    bool eventsDue = false;
    int sendFails = 0;
    // The guest's.
    online_gunwire::Played played;
    std::uint64_t heardEpoch = 0;
    int eventLines = 0;
};
OnlineGunWireState g_onlineGunWire;

std::string OnlineGunWireText(const std::vector<online_gunwire::Gun>& guns) {
    std::string s;
    for (const auto& g1 : guns) {
        char one[64];
        std::snprintf(one, sizeof one, "%s%04X %s%s Lv %u", s.empty() ? "" : ", ", g1.item,
                      std::string(rm::ElementName(static_cast<rm::Element>(g1.element))).c_str(), g1.evolved ? " (evolved)" : "",
                      static_cast<unsigned>(g1.level));
        s += one;
    }
    return s.empty() ? std::string("none") : s;
}

// The element guns this PC paints now (UpdateGunLooks): online, both players' as the host's run has them, this PC's player's
// first. Empty outside an online run, or before the host's word came.
std::vector<online_gunwire::Gun> OnlineGunLooksWanted() {
    OnlineGunWireState& s = g_onlineGunWire;
    if (!OnlineLooksRun()) {
        if (s.known) RM_LOGI("online guns: the online run is over: the guns' looks are the game's again");
        if (s.run || s.known) s = {};
        return {};
    }
    // Kept through the travel to the next arena (no startup for a moment); another run's are not this one's.
    if (!s.known || (g_onlineStageStartup && g_onlineStageStartup->firstEpoch && s.run != g_onlineStageStartup->firstEpoch)) return {};
    return online_gunwire::LooksFor(g->onlineWave.isHost ? 0 : 1, s.seats);
}

// Both seats' element guns as this PC has them now (the host: its session's; the guest: the host's word), for the flamethrower's
// streams (flame_streams.h); null outside an online run or before the host's word came. No side effects (OnlineGunLooksWanted's).
const std::array<std::vector<online_gunwire::Gun>, 2>* OnlineSeatGunsNow() {
    const OnlineGunWireState& s = g_onlineGunWire;
    if (!OnlineLooksRun() || !s.known) return nullptr;
    if (g_onlineStageStartup && g_onlineStageStartup->firstEpoch && s.run != g_onlineStageStartup->firstEpoch) return nullptr;
    return &s.seats;
}

const char* OnlineBlastName(online_gunwire::BlastFrom from) {
    return from == online_gunwire::BlastFrom::Bomblet ? "a bomblet" : "an Explosive kill's blast";
}

// The host's run set off a blast or a cloud on its enemies (ApplyProc, a bomblet's landing): its look for the guest's PC too,
// with the next message. `reachCm`: a blast's reach (centimetres).
void NoteOnlineGunEvent(online_gunwire::EventKind kind, std::uintptr_t enemy, const float at[3], double now, float reachCm = 0.0f,
                        online_gunwire::BlastFrom from = online_gunwire::BlastFrom::Explosive) {
    if (!OnlineHostSpecialsSession()) return;
    const auto id = enemy ? static_cast<std::uint16_t>(ReadOr<std::uint32_t>(enemy + 0xD80, 0) & 0xFFFFu) : std::uint16_t{0};
    const std::uint8_t reach = online_gunwire::ReachTenths(reachCm / 100.0);
    const std::uint16_t serial = g_onlineGunWire.events.Add(kind, id, {at[0], at[1], at[2]}, now, reach, from);
    g_onlineGunWire.eventsDue = true;
    static int told = 0;
    if (told++ < 30)
        RM_LOGI("online guns: host: %s %u at %.0f %.0f %.0f (enemy %u, reach %.1f m) goes to the guest's PC",
                kind == online_gunwire::EventKind::Cloud ? "Plague's cloud" : OnlineBlastName(from), serial, at[0], at[1], at[2], id,
                kind == online_gunwire::EventKind::Blast ? reach / 10.0 : 0.0);
}

// ---- the guest's PC: did the host's throw reach the enemies here? ---------------------------------------------------------------
// After each of the host's blasts the guest's PC plays, the enemies standing within its reach here (a metre more: the two PCs'
// places differ a little), each with its class's Flyoff action, watched for a moment: those whose action becomes it were thrown
// here too (the host's game's own action message). One line a blast (bounded).
struct BlastThrowWatch {
    std::uint16_t serial = 0;
    online_gunwire::BlastFrom from = online_gunwire::BlastFrom::Explosive;
    float reach = 0.0f;  // cm
    double until = 0.0;
    std::map<std::uintptr_t, int> nearby;  // enemy -> its class's Flyoff action (-1 none)
    std::set<std::uintptr_t> thrown;
};
std::vector<BlastThrowWatch> g_blastThrowWatches;
int g_blastThrowLines = 0;
constexpr double kBlastThrowWatch = 1.5;  // seconds an enemy near a blast is watched
constexpr int kBlastThrowLines = 30;

void WatchBlastThrows(const online_gunwire::Event& e, double now) {
    if (e.reach == 0 || g_blastThrowLines >= kBlastThrowLines || g_blastThrowWatches.size() >= 8) return;
    BlastThrowWatch w;
    w.serial = e.serial;
    w.from = e.from;
    w.reach = e.reach * 10.0f;
    w.until = now + kBlastThrowWatch;
    for (const engine::EnemyState& en : engine::ReadEnemyStates()) {
        if (en.hp <= 0) continue;
        const float x = ReadOr<float>(en.object + re5::off::kUnitPosition, 0.0f), z = ReadOr<float>(en.object + re5::off::kUnitPosition + 8, 0.0f);
        if (std::hypot(x - e.at[0], z - e.at[2]) > w.reach + 100.0f) continue;
        w.nearby[en.object] = FlyoffActionOf(en.object);
    }
    g_blastThrowWatches.push_back(std::move(w));
}

void DriveBlastThrowWatches(double now) {
    for (auto it = g_blastThrowWatches.begin(); it != g_blastThrowWatches.end();) {
        BlastThrowWatch& w = *it;
        for (const auto& [enemy, flyoff] : w.nearby) {
            if (flyoff >= 0 && engine::CurrentActionId(enemy) == flyoff) w.thrown.insert(enemy);
        }
        if (now < w.until) {
            ++it;
            continue;
        }
        std::size_t can = 0;
        std::string thrown, still;
        for (const auto& [enemy, flyoff] : w.nearby) {
            if (flyoff < 0) continue;
            ++can;
            std::string& to = w.thrown.count(enemy) ? thrown : still;
            if (to.size() < 160) to += (to.empty() ? "" : ", ") + engine::ClassName(enemy);
        }
        if (g_blastThrowLines < kBlastThrowLines) {
            ++g_blastThrowLines;
            RM_LOGI("online guns: guest: %zu of %zu enemies near %s %u (%.1f m) thrown here in %.1f s%s%s%s%s%s", w.thrown.size(), can,
                    OnlineBlastName(w.from), w.serial, w.reach / 100.0, kBlastThrowWatch, thrown.empty() ? "" : " (", thrown.c_str(),
                    thrown.empty() ? "" : ")", still.empty() ? "" : "; not thrown: ", still.c_str());
        }
        it = g_blastThrowWatches.erase(it);
    }
}

// The guest's PC: one of the host's events, its look here.
void PlayOnlineGunEvent(const online_gunwire::Event& e, double now) {
    OnlineGunWireState& s = g_onlineGunWire;
    bool shown = false;
    const char* what = e.kind == online_gunwire::EventKind::Cloud ? "Plague's cloud" : "a blast";
    if (e.kind == online_gunwire::EventKind::Cloud) {
        const std::string miasma = rm::fx::FlameEffectPath(rm::fx::kMiasmaCode, 0);
        std::uintptr_t unit = 0;
        if (e.enemy) {
            for (const engine::EnemyState& en : engine::ReadEnemyStates()) {
                if (static_cast<std::uint16_t>(ReadOr<std::uint32_t>(en.object + 0xD80, 0) & 0xFFFFu) == e.enemy) {
                    unit = en.object;
                    break;
                }
            }
        }
        if (engine::EffectInMemory(miasma.c_str())) {
            shown = unit ? engine::PlayEffect(miasma.c_str(), unit) : engine::Caps().effectsAt && engine::StartEffectAt(miasma.c_str(), e.at.data(), 1.0f) != 0;
        }
        if (s.eventLines++ < 20)
            RM_LOGI("online guns: guest: received Plague's cloud %u (enemy %u %s) at %.0f %.0f %.0f, %.1f s old: %s", e.serial, e.enemy,
                    unit ? "here" : "not here", e.at[0], e.at[1], e.at[2], e.tenths / 10.0, shown ? "its look played" : "its look NOT in memory");
        return;
    }
    what = OnlineBlastName(e.from);
    shown = RealBlast(e.at.data(), 0, e.from == online_gunwire::BlastFrom::Bomblet ? "the host's bomblet" : "the host's Explosive kill", now);
    if (s.eventLines++ < 30)
        RM_LOGI("online guns: guest: received %s %u at %.0f %.0f %.0f (reach %.1f m), %.1f s old: %s", what, e.serial, e.at[0], e.at[1], e.at[2],
                e.reach / 10.0, e.tenths / 10.0, shown ? "its explosion played here" : "its explosion NOT shown");
    WatchBlastThrows(e, now);
}

// Each tick of an online arena and its intermission (online_stage_engine_runtime.inc, with Nemesis'): the host's guns and events
// to the guest; the guest's PC takes the host's word.
void DriveOnlineGunWire(OnlineExperimentalStartup& startup, double now) {
    OnlineGunWireState& s = g_onlineGunWire;
    if (!startup.epoch || !startup.firstEpoch || !g->content) return;
    if (s.run != startup.firstEpoch) {
        const bool host = g->onlineWave.isHost;
        s = {};
        s.run = startup.firstEpoch;
        g_blastThrowWatches.clear();
        g_blastThrowLines = 0;
        AllowRealBlastsAgain();  // a grenade with a network id last session: this one tries real explosions again
        RM_LOGI("online guns: %s: a new online run: both players' element guns %s", host ? "host" : "guest",
                host ? "from this PC's run, sent to the guest's PC" : "from the host's word");
    }
    if (g->onlineWave.isHost) {
        auto* session = startup.bridge ? startup.bridge->Session() : nullptr;
        if (!session || !session->active()) return;
        if (now - s.sentAt < 0.25 && s.sentEpoch == startup.epoch) return;
        std::array<std::vector<online_gunwire::Gun>, 4> guns;
        for (int seat = 0; seat < session->Seats(); ++seat) {
            session->WithSeatRun(seat, [&](rm::RunController& r) {
                int left = 0;
                guns[seat] = online_gunwire::SeatGuns(*g->content, r.state().weapons, &left);
            });
        }
        if (!s.known || s.seats[0] != guns[0] || s.seats[1] != guns[1]) {
            s.seats = {guns[0], guns[1]};
            s.known = true;
        }
        bool sent = true, attempted = false;
        const auto sequence = s.sentEpoch == startup.epoch ? s.sequence + 1 : 1;
        online_gunwire::Message m;
        for (int seat = 1; seat < session->Seats(); ++seat) {
            netprobe::PeerScope select(seat - 1);
            auto& previous = s.sent[seat - 1];
            m = {};
            m.epoch = startup.epoch;
            m.sequence = sequence;
            online_gunwire::PutGuns(m, 0, guns[0]);
            online_gunwire::PutGuns(m, 1, guns[seat]);
            s.events.Put(m, now);
            const bool changed = previous.epoch != m.epoch || m.guns != previous.guns || m.gunCount != previous.gunCount || s.eventsDue;
            if (!changed && now - s.sentAt < 1.0) continue;
            attempted = true;
            if (netprobe::SendGunWire(m)) previous = m;
            else {
                sent = false;
                if (s.sendFails++ < 6) RM_LOGW("online guns: host: message %u for P%d not sent", sequence, seat + 1);
            }
        }
        if (attempted) {
            s.sequence = sequence;
            s.sentEpoch = startup.epoch;
            s.sentAt = now;
            if (sent) s.events.Sent(m);
            s.eventsDue = !sent || s.events.Unsent(now);
        }
        return;
    }
    DriveBlastThrowWatches(now);
    const auto m = netprobe::LatestGunWire(startup.epoch);
    if (!m) return;
    const std::array<std::vector<online_gunwire::Gun>, 2> seats{online_gunwire::GunsOf(*m, 0), online_gunwire::GunsOf(*m, 1)};
    if (!s.known || seats != s.seats) {
        RM_LOGI("online guns: guest: received the host's element guns: host %s; guest (this PC's player) %s", OnlineGunWireText(seats[0]).c_str(),
                OnlineGunWireText(seats[1]).c_str());
        s.seats = seats;
        s.known = true;
    }
    if (s.heardEpoch != startup.epoch) s.heardEpoch = startup.epoch;
    for (const online_gunwire::Event& e : s.played.Fresh(*m)) PlayOnlineGunEvent(e, now);
}

// ---- pack guns by each player's own packs (item 4) ------------------------------------------------------------------------------

// The pack uniques (weapons.json "named" with needs_mod) whose weapon mod this PC's mods folder has: what the lobby is told
// (online_gunwire::EncodePacks), what the host's seat 0 is offered.
rm::StringSet OnlinePacksHere() {
    return g->content ? online_gunwire::KnownPacks(*g->content, g->run->installed_mod_weapons()) : rm::StringSet{};
}

std::string OnlinePacksText(const rm::StringSet& ids) {
    std::string s;
    for (const std::string& id : ids) s += (s.empty() ? "" : ", ") + id;
    return s.empty() ? std::string("none") : s;
}

// The host's: each seat's pack guns for its session's offers (online_stage_startup.h pairPacks): this PC's own for its player,
// the partner's lobby word for the guest's (none when not read, or an older build's: no pack gun for the guest).
std::array<rm::StringSet, 2> OnlinePairPacks() {
    std::array<rm::StringSet, 2> seats;
    if (!g->content) return seats;
    seats[0] = OnlinePacksHere();
    const auto text = online_sessions::PartnerPacks();
    const auto theirs = text ? online_gunwire::DecodePacks(*text) : std::nullopt;
    if (theirs) seats[1] = online_gunwire::KnownPacks(*g->content, *theirs);
    static std::string told = "-";
    const std::string line = OnlinePacksText(seats[0]) + "|" + OnlinePacksText(seats[1]) + "|" + (text ? *text : "?");
    if (line != told) {
        told = line;
        RM_LOGI("online packs: host: pack guns offered to the host's player: %s; to the guest: %s%s", OnlinePacksText(seats[0]).c_str(),
                OnlinePacksText(seats[1]).c_str(),
                !text || text->empty() ? " (the partner's word not read yet: no pack gun for the guest this run)"
                : !theirs ? " (the partner's word is not one this build reads: an older build)" : "");
    }
    return seats;
}

// ---- the rocket launcher back at the clear (item 5) ----------------------------------------------------------------------------

// One one-use gun back in this PC's player's bag at the online clear (OnlineStageIntermission::RestockAtClear): loaded where it is
// when the bag kept it empty, left alone when it is there loaded, else made in a free cell as the travel's restock makes one
// (OnlineCreateLocalRecord, the online bag write: never GiveItem's, which clears every player's back-gun cache, the partner's
// copy's too); never without its model in memory or a free cell (then the next arena's start puts it back, as before). False: the
// bag cannot be touched now, as every other online bag write waits (the player reloading, using an item or changing weapons, its
// control not its own, the partner's copy's gun cache pointing into it): the next tick tries again (the second read, 2026-12-28).
bool OnlineRestockOneAtClear(std::uint16_t item, const char* who) {
    const auto player = engine::LocalPlayer();
    if (!player || !engine::Caps().inventory || ItemScreenOpen()) {
        RM_LOGI("online restock: %s: %04X not at the clear (no player or inventory now): the next arena's start puts it back", who, item);
        return true;
    }
    const std::string action = engine::CurrentActionName(player);
    if (ReadOr<int>(player + re5::off::kPlayerControl, -1) != 0 || !OnlineRemoteCachesDisjoint(player) ||
        (!(ReadOr<std::uint32_t>(player + re5::off::kPlayerActionFlags, 0) & re5::off::kActionDone) &&
         (action.find("reload") != std::string::npos || action.find("item_use") != std::string::npos ||
          action.find("weapon_change") != std::string::npos)))
        return false;
    if (ReloadEmptyRestock(item, "the next arena")) {
        RM_LOGI("online restock: %s: at the clear: %04X loaded where it is in the bag", who, item);
        return true;
    }
    for (const auto& [id, count] : ReadInventoryOf(player)) {
        if (id != item) continue;
        RM_LOGI("online restock: %s: at the clear: %04X is in the bag already (%d)", who, item, count);
        return true;
    }
    const auto grid = ReadGrid();
    const auto free = std::find_if(grid.begin(), grid.end(), [](const GridCell& c) { return !c.record; });
    std::uintptr_t record = 0;
    if (free != grid.end() && WeaponModelLoaded(item)) {
        const auto make = MakeItemId(item);
        const int full = std::max(1, ReadOr<std::int32_t>(ItemRecord(make) + 8, 1));
        const auto made = OnlineCreateLocalRecord(player, make, 1);
        if (made && OnlineOwnsRecord(player, made) && SlotItemId(made) == item && ReadOr<int>(made + re5::off::kSlotEquipped, -1) == 0 &&
            OnlineForgetLocalBackGun(player, made) && SafeStore<int>(made + kSlotCell, static_cast<int>(free - grid.begin())) &&
            SafeStore<int>(made + re5::off::kSlotMax, full) && SafeStore<int>(made + re5::off::kSlotCount, full))
            record = made;
    }
    RM_LOGI("online restock: %s: at the clear: %04X %s", who, item,
            record ? "back in the bag for the next arena (SHOP and ORGANIZE show it)"
                   : free == grid.end() ? "not made now (no free cell): the next arena's start puts it back"
                                        : "not made now (its model is not in memory, or the record could not be made): the next arena's start puts it back");
    if (record) g->toasts.Push(GridItemName(item) + " is back for the next arena");
    return true;
}
