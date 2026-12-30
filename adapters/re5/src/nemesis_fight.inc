// Nemesis as a boss in the game (desk nemesis-as-a-boss; the user's answers on the workshop, 2026-12-25,
// https://claude.ai/artifact/XozXw3sDXawYUGbiRVD2rR; rm::EconomyConfig::Nemesis, the pure rules nemesis_fight.h). His fight runs
// where his run is: a solo run's arena (the arena's boss, g->boss) and an online host's (its boss, OnlineBossUnit). Three acts:
// his gatling, armored (his hits take armor_share); a knee and a supply case at his feet; rockets between his bursts, his red line
// settling on one of you first (the blast lands where it points, cover takes it); a knee and a case; the hunt, enraged (lose him
// and he comes back behind you). A player's rocket takes him straight to his next knee. Online, the host tells the guest's PC
// his act, knee, line, blasts and returns (online_nemesis.h, "RMN1"): that PC draws the line, sets off each blast for its own
// player and drops its own player's case. Every step logs a line beginning "nemesis:". Included in mod.cpp below the Nightmare
// bosses (nightmare_drive.inc).

namespace nemfight = rmre5::nemesis;
namespace nemwire = rmre5::online_nemesis;

const rm::WeaponBaseDef* OnlineGunOf(int seat, std::uintptr_t unit);      // mod.cpp, the gun a seat holds online

// A supply case of his at a knee: a time statue of this PC's, its contents this PC's players' when it breaks.
struct NemesisCase {
    std::uintptr_t unit = 0;
    std::array<float, 3> at{};
    int knee = 0;
};

// What a case gives one player: an item and its count.
struct NemesisGift {
    std::uint32_t item = 0;
    int count = 0;
};

struct NemesisFight {
    int generation = -1;
    std::uint64_t epoch = 0;     // online: the arena's (the guest's message, the host's sends)
    bool host = false;           // the fight runs here (solo, the online host)
    bool guest = false;          // the guest's PC, from the host's message
    std::uintptr_t unit = 0;     // his unit (the host's), or the guest's copy of him
    nemfight::Tuning tuning;
    int lastAct = 2;
    int act = -1;                // the act shown (-1: not met yet)
    bool down = false;
    double downAt = -1.0, downUntil = 0.0;
    std::string downAction;
    bool kneeHeld = false;
    int knees = 0;
    bool introduced = false;
    bool nightmare = false;      // his Nightmare (the host's run; the guest's from the message)
    // His rockets (the host's).
    nemfight::Rocket rocket;
    std::uintptr_t aimPlayer = 0;
    std::array<float, 3> from{}, to{};
    std::uint16_t blasts = 0;
    std::array<float, 3> blastAt{};
    std::uint8_t blastSeat = 0;
    // The hunt (the host's).
    nemfight::Hunt hunt;
    double huntCheckAt = 0.0;
    std::uint8_t hunts = 0, huntSeat = 0;
    // A player's rocket hit him (the hooks' Outgoing, NemesisHitShare): his next knee at the next tick.
    bool rocketKnee = false;
    int rocketSeat = 0;
    // Online, the host's sends.
    std::uint32_t sequence = 0;
    double sentAt = -1.0;
    nemwire::Message sent;
    double endedAt = -1.0;       // the fight ended here: "no fight" sent a little longer
    // Online, the guest's: the host's newest message as applied.
    bool heard = false;
    std::uint16_t blastSeen = 0;
    std::uint8_t huntSeen = 0;
    nemwire::Aim aim;
    double aimHeardAt = -1.0;
    // The cases standing, and what this PC still has to grant online (the chests' guarded grant, one at a time).
    std::vector<NemesisCase> cases;
    std::vector<NemesisGift> grants;
    std::vector<NemesisGift> granted;
    double grantSince = -1.0;
    std::uint32_t grantRevision = 0x3000;
    online_inventory::Journal journal;
};
NemesisFight g_nemesis;

std::mt19937& NemesisRng() {
    static std::mt19937 rng(static_cast<unsigned>(GetTickCount64() ^ 0x4E454D31u));
    return rng;
}

std::array<float, 3> NemesisAt(std::uintptr_t unit) {
    float p[3] = {};
    UnitPosition(unit, p);
    return {p[0], p[1], p[2]};
}

// The human players standing (seat, unit) in this match: solo's seats; online seat 0 the host's player and 1 the guest's (the
// message's seats), never by HumanPlayerInSlot there (the second read: the partner's character is no local player and need not
// be listed in it, BossFightPlayer): the host's arena binding (g_onlineStageCombat), else the game's players by who controls
// them (this PC's, the partner's: the guest's PC).
std::vector<std::pair<int, std::uintptr_t>> NemesisPlayers(bool online) {
    std::vector<std::pair<int, std::uintptr_t>> out;
    const auto add = [&](int seat, std::uintptr_t unit) {
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        if (unit && hp && hp->hp > 0) out.emplace_back(seat, unit);
    };
    if (online) {
        const bool host = g->onlineWave.isHost;
        if (host && g_onlineStageCombat.started && g_onlineStageCombat.context.generation == g->matchGeneration) {
            for (int seat = 0; seat < g_onlineStageCombat.context.players; ++seat)
                if (!(g_onlineStageCombat.falls.mask & (1u << seat)))
                    add(seat, g_onlineStageCombat.context.actors[static_cast<std::size_t>(seat)].object);
            return out;
        }
        const auto group = netprobe::CurrentGroup();
        if (!group.Pair()) {
            for (const auto& actor : engine::ReadPlayers().players) {
                if (!actor.object || IsBackupPartner(actor.object)) continue;
                if (const int seat = group.RunSeat(actor.number); seat >= 0) add(seat, actor.object);
            }
            return out;
        }
        std::uintptr_t mine = 0, theirs = 0;
        for (const auto& p : engine::ReadPlayers().players) {
            if (!p.object || IsBackupPartner(p.object)) continue;  // Josh's Sheva: neither player
            if (p.control == 0 && !mine) mine = p.object;
            else if (p.control == 2 && !theirs) theirs = p.object;
        }
        add(0, host ? mine : theirs);
        add(1, host ? theirs : mine);
        return out;
    }
    const int slots = std::max(1, g->run->SeatCount());
    for (int slot = 0; slot < slots; ++slot) add(slot, slots > 1 ? engine::HumanPlayerInSlot(slot) : engine::LocalPlayer());
    return out;
}

// Test the current location and every proposed landing against the same set of watchers.
bool NemesisSeen(const Watchers& w, bool online, const float pos[3]) {
    if (AnyoneMaySee(w, pos)) return true;
    if (!online || w.views.empty()) return false;  // without a camera AnyoneMaySee already checked every facing
    return nemfight::SeenByGuest(w.units, engine::LocalPlayer(), [&](std::size_t i) {
        return PlayerMaySee(w.units[i], w.players[i], pos);
    });
}

// ---- the supply case --------------------------------------------------------------------------------------------------------
// One player's (this turn's; online this PC's): rounds for two of the guns they carry (the one in the hands first; each kind of
// rounds once; the supply crates' counts by class), and one of a green herb, a hand grenade or a flash grenade.
std::vector<NemesisGift> NemesisCaseGifts() {
    std::vector<NemesisGift> out;
    const auto& rounds = g->content->economy().supply_crates.rounds;
    std::vector<std::uint32_t> ammoSeen;
    const auto addGun = [&](std::uint32_t id) {
        if (ammoSeen.size() >= 2 || !supply::IsGun(id)) return;
        const std::uint32_t ammo = AmmoItemForGun(id);
        if (ammo == 0 || std::find(ammoSeen.begin(), ammoSeen.end(), ammo) != ammoSeen.end()) return;
        const rm::WeaponBaseDef* w = WeaponForItem(id);
        const std::string category = w != nullptr ? std::string(rm::WeaponCategoryName(w->category))
                                     : RecordItemId(id) == kItemGrenadeLauncher || IsLauncherRoundsItem(id) ? "launcher" : "";
        const auto it = rounds.find(category);
        if (it == rounds.end() || it->second <= 0) return;
        ammoSeen.push_back(ammo);
        out.push_back({ammo, it->second});
    };
    if (const std::uintptr_t slot = EquippedGunSlot()) addGun(SlotItemId(slot));
    for (const GridCell& c : ReadGrid()) {
        if (c.record) addGun(c.id);
    }
    static constexpr std::array<std::uint32_t, 3> kExtras{0x0305, 0x0106, 0x0108};  // green herb, hand grenade, flash grenade
    out.push_back({kExtras[std::uniform_int_distribution<std::size_t>(0, kExtras.size() - 1)(NemesisRng())], 1});
    return out;
}

lootcard::Card NemesisCaseCard(const std::vector<NemesisGift>& given, int lost) {
    lootcard::Card card;
    card.kind = lootcard::Kind::Crate;
    card.title = "NEMESIS' SUPPLY CASE";
    if (lost > 0) card.note = std::to_string(lost) + " LOST: NO ROOM";
    for (const NemesisGift& gift : given) {
        if (gift.count <= 0) continue;
        lootcard::Part part;
        part.item = gift.item;
        part.name = Upper(GridItemName(gift.item));
        part.count = "x" + std::to_string(gift.count);
        card.parts.push_back(std::move(part));
    }
    return card;
}

// Solo and split screen: each player's own case contents straight into their grid (the run's storage when it is full).
void GiveNemesisCase(double now) {
    ForEachSeatTurn([&] {
        const int seat = std::clamp(g_adapterSeat, 0, 3);
        const std::uintptr_t player = engine::LocalPlayer();
        const auto hp = player ? engine::ReadHp(player) : std::nullopt;
        if (!player || !hp || hp->hp <= 0) return;
        std::vector<NemesisGift> given;
        int lost = 0;
        std::string line;
        for (const NemesisGift& gift : NemesisCaseGifts()) {
            const int inGrid = std::max(0, GiveItem("nemesis case", gift.item, gift.count));
            const int stored = inGrid < gift.count ? std::max(0, KeepInRunStash(gift.item, gift.count - inGrid, "did not fit")) : 0;
            given.push_back({gift.item, inGrid + stored});
            lost += std::max(0, gift.count - inGrid - stored);
            line += Fmt(" %04X x%d (%d in the grid, %d stored)", static_cast<unsigned>(gift.item), gift.count, inGrid, stored);
        }
        RM_LOGI("nemesis: seat %d opened his supply case:%s", seat, line.c_str());
        PushLoot(seat, NemesisCaseCard(given, lost), now);
    });
}

// A case at his feet for this PC's players (a time statue: shoot it or kick it open).
void DropNemesisCase(std::uintptr_t boss, int knee, double now) {
    if (!boss || !world::Available()) {
        // Nowhere to put it (the guest's copy of him not here at his knee, no world calls): what it holds comes now (the second
        // read: the guest's player got nothing).
        RM_LOGI("nemesis: knee %d: no supply case placed (%s): the contents now", knee, boss ? "no world calls" : "his unit is not here");
        if (OnlineArenaOwnsMatch()) {
            for (const NemesisGift& gift : NemesisCaseGifts()) g_nemesis.grants.push_back(gift);
        } else {
            GiveNemesisCase(now);
        }
        return;
    }
    const std::array<float, 3> at = NemesisAt(boss);
    std::optional<std::array<float, 3>> nearest;
    float best = -1.0f;
    for (const auto& [slot, unit] : NemesisPlayers(OnlineArenaOwnsMatch())) {
        const std::array<float, 3> p = NemesisAt(unit);
        const float d = std::hypot(p[0] - at[0], p[2] - at[2]);
        if (best < 0.0f || d < best) {
            best = d;
            nearest = p;
        }
    }
    std::array<float, 3> spot = nemfight::CaseSpot(at, nearest ? &*nearest : nullptr);
    float floorY = 0.0f;
    if (FloorAt(spot[0], spot[1], spot[2], floorY)) spot[1] = floorY;
    const std::uintptr_t statue = world::PlaceChest(spot.data(), 30);
    RM_LOGI("nemesis: knee %d: his supply case at %.0f %.0f %.0f -> %08X%s", knee, spot[0], spot[1], spot[2], static_cast<unsigned>(statue),
            statue ? "" : " (NOT placed: the contents now)");
    if (!statue) {
        // No statue: what it holds comes straight to the players (as it would have).
        if (OnlineArenaOwnsMatch()) {
            for (const NemesisGift& gift : NemesisCaseGifts()) g_nemesis.grants.push_back(gift);
        } else {
            GiveNemesisCase(now);
        }
        return;
    }
    g_nemesis.cases.push_back({statue, spot, knee});
    g->toasts.Push("Nemesis dropped a supply case: break it open");
}

// A time statue broke (solo's OpenChests, online's chests' Collect): his case's opens for this PC's players. False: not his.
bool NemesisCaseBroken(std::uintptr_t unit, const float pos[3], double now) {
    NemesisFight& f = g_nemesis;
    if (f.generation != g->matchGeneration) return false;
    for (auto it = f.cases.begin(); it != f.cases.end(); ++it) {
        const bool same = unit != 0 && it->unit == unit;
        const bool there = pos != nullptr && std::hypot(pos[0] - it->at[0], pos[2] - it->at[2]) <= 20.0f && std::fabs(pos[1] - it->at[1]) <= 50.0f;
        if (!same && !there) continue;
        RM_LOGI("nemesis: his supply case of knee %d broke open", it->knee);
        f.cases.erase(it);
        if (OnlineArenaOwnsMatch()) {
            for (const NemesisGift& gift : NemesisCaseGifts()) f.grants.push_back(gift);
        } else {
            GiveNemesisCase(now);
        }
        return true;
    }
    return false;
}

// Online: the case's contents into this PC's grid through the chests' guarded grant, one at a time (five seconds each at most),
// then its card.
void DriveNemesisGrants(double now) {
    NemesisFight& f = g_nemesis;
    if (f.grants.empty()) {
        f.grantSince = -1.0;
        return;
    }
    if (f.grantSince < 0.0) f.grantSince = now;
    const NemesisGift gift = f.grants.front();
    const auto got = g_onlineChests.Grant(f.grantRevision, static_cast<std::uint16_t>(gift.item), static_cast<std::uint32_t>(gift.count),
                                          f.journal, "nemesis case");
    if (!got && now - f.grantSince < 5.0) return;
    const int given = got ? std::max(0, *got) : 0;
    RM_LOGI("nemesis: online: his case gave %d of %d %04X%s", given, gift.count, static_cast<unsigned>(gift.item),
            !got ? " (not given in 5 s)" : *got < 0 ? " (the grid could not be checked after)" : *got == 0 ? " (no room)" : "");
    f.granted.push_back({gift.item, given});
    f.grants.erase(f.grants.begin());
    ++f.grantRevision;
    f.grantSince = -1.0;
    if (!f.grants.empty()) return;
    PushLoot(0, NemesisCaseCard(f.granted, 0), now);
    f.granted.clear();
}

// ---- his fight (the host's) -----------------------------------------------------------------------------------------------
struct NemesisNowView {
    std::uintptr_t unit = 0;
    const rm::MapBoss* boss = nullptr;
    bool online = false;
    int left = 0;           // his phases left (the run's)
    bool down = false;
    double downUntil = 0.0;
    std::string downAction;
};

// The fight being run here now, if it is his: a solo run's arena, or the online host's.
std::optional<NemesisNowView> NemesisHere() {
    const auto& nem = g->content->economy().nemesis;
    if (!nem.enabled || !g->match.inMatch) return std::nullopt;
    NemesisNowView v;
    if (!OnlineArenaOwnsMatch()) {
        const rm::MapDef* map = CurrentMap();
        if (!g->run->HasActiveRun() || g->run->phase() != rm::Phase::ArenaActive || map == nullptr || !map->boss || !nem.Is(map->stage) ||
            g->boss.dead || !g->boss.unit)
            return std::nullopt;
        // His files did not come and his champion fights instead (RunController::BossToChampion): not his fight (the second read).
        if (g->run->BossFellBack() || engine::ClassName(g->boss.unit) != map->boss->unit_class) return std::nullopt;
        v.unit = g->boss.unit;
        v.boss = &*map->boss;
        // A Nightmare's own tuning over his (the director's copy: rockets and the hunt from the first second).
        if (g->run->Nightmare() != nullptr && g->run->director() != nullptr && g->run->director()->map().boss) v.boss = &*g->run->director()->map().boss;
        v.left = g->run->BossPhasesLeft();
        v.down = BossIsDown(v.unit);
        v.downUntil = g_bossDown.until;
        v.downAction = g_bossDown.phase.down_action;
        return v;
    }
    if (!g->onlineWave.isHost) return std::nullopt;
    const rm::MapDef* map = OnlineBossMap();
    if (map == nullptr || !nem.Is(map->stage)) return std::nullopt;
    std::uintptr_t unit = 0;
    const rm::MapBoss* boss = OnlineTunedBoss(unit);
    auto* session = OnlineHostSpecialsSession();
    if (boss == nullptr || !unit || session == nullptr || g_onlineStageCombat.boss.beaten) return std::nullopt;
    v.unit = unit;
    v.boss = boss;
    v.online = true;
    v.left = session->BossPhasesLeft();
    const auto& phases = g_onlineStageCombat.bossPhases;
    v.down = phases.down();
    v.downUntil = phases.downAt() + phases.phase().seconds;
    v.downAction = phases.phase().downAction;
    return v;
}

void NemesisSetSpeed(std::uintptr_t unit, double speed, const std::string& name, double now) {
    ResetTraitsFor(g->matchGeneration);
    TraitState& t = g_traits[unit];
    if (t.name.empty()) {
        t.name = name;
        t.bornAt = now;
        t.lastHurt = now;
        UnitPosition(unit, t.at);
    }
    t.nemesis = true;
    t.act = speed;
}

void NemesisNotice(const std::string& text, double now, double seconds = 4.0) {
    g->notice = text;
    g->noticeUntil = now + seconds;
}

// His act begins: its banner (the workshop's p-line: ROCKETS, THE HUNT) and its line.
void NemesisActBegins(NemesisFight& f, int act, double now) {
    const std::string banner = nemfight::ActBanner(f.tuning, act);
    if (!banner.empty()) {
        NemesisNotice(banner, now);
        if (nemfight::Rockets(f.tuning, act) && !nemfight::Rockets(f.tuning, act - 1)) g->toasts.Push("His red line settles on one of you: get behind cover");
        if (nemfight::Hunts(f.tuning, act) && !nemfight::Hunts(f.tuning, act - 1)) g->toasts.Push("Lose him and he comes back behind you");
    }
    RM_LOGI("nemesis: act %d of %d begins%s%s%s%s", act + 1, f.lastAct + 1, banner.empty() ? "" : (": " + banner).c_str(),
            nemfight::Armored(f.tuning, act) ? ", armored" : "", nemfight::Enraged(f.tuning, act) ? ", enraged" : "",
            f.host ? "" : " (the host's word)");
}

// His first sight here: his name and his mod's maker (pq-credit), "S.T.A.R.S..." (the workshop's p-line), his act's banner.
void NemesisIntro(NemesisFight& f, double now, bool nightmare) {
    f.introduced = true;
    const auto& nem = g->content->economy().nemesis;
    const rm::EconomyConfig::EnemyMod* mod = g_wornEnemyMod == nem.mod ? g->content->economy().FindEnemyMod(nem.mod) : nullptr;
    if (!nightmare) NemesisNotice(mod != nullptr ? "NEMESIS - MOD BY " + Upper(Plain(mod->author)) : std::string("NEMESIS"), now);
    g->toasts.Push("S.T.A.R.S...");
    if (mod != nullptr) NoteModEnemyMet(*mod);
    RM_LOGI("nemesis: met (%s, %s)%s: rockets from act %d, the hunt from act %d, armored before act %d (x%.2f), enraged from act %d (x%.2f)",
            f.host ? (OnlineArenaOwnsMatch() ? "the online host's fight" : "a solo run's fight") : "the online guest, the host's fight",
            mod != nullptr ? "his mod's look" : "the Gatling Majini's look (no mod here)", nightmare ? ", his Nightmare" : "", f.tuning.rocketsFrom + 1,
            f.tuning.huntFrom + 1, f.tuning.armoredUntil + 1, f.tuning.armorShare, f.tuning.enrageFrom + 1, f.tuning.enrageSpeed);
}

// A rocket lands at `at` (the blast's middle): the blast's look, a ring of its reach, and this PC's own players hurt within it
// with nothing in between (each PC hurts its own player online).
void NemesisBlast(const nemfight::Tuning& t, const std::array<float, 3>& at, int seat, double now) {
    std::array<float, 3> feet = {at[0], at[1] - nemfight::kChestHeight, at[2]};
    float floorY = 0.0f;
    if (FloorAt(at[0], at[1] - nemfight::kChestHeight, at[2], floorY)) feet[1] = floorY;
    RealBlast(feet.data(), seat, "Nemesis' rocket", now);
    AddFloorRing(feet.data(), now, static_cast<float>(t.radius), IM_COL32(255, 60, 40, 220));
    const bool online = OnlineArenaOwnsMatch();
    int hurt = 0, covered = 0;
    ForEachSeatTurn([&] {
        const std::uintptr_t player = engine::LocalPlayer();
        const auto hp = player ? engine::ReadHp(player) : std::nullopt;
        if (!player || !hp || hp->hp <= 0) return;
        const std::array<float, 3> p = NemesisAt(player);
        const double share = nemfight::BlastShare(t, feet, p);
        if (share <= 0.0) return;
        // Cover between the blast and them takes it.
        const float from[3] = {at[0], feet[1] + nemfight::kChestHeight, at[2]};
        const float to[3] = {p[0], p[1] + nemfight::kChestHeight, p[2]};
        if (const auto hit = engine::CastSegment(from, to); hit && hit->Blocked()) {
            ++covered;
            return;
        }
        const double mult = online ? OnlineLocalExplosionShare() : g->run->state().character.build.explosion_damage_mult;
        HurtPlayerBy(player, std::clamp(g_adapterSeat, 0, 3), share * mult, "Nemesis' rocket");
        ++hurt;
    });
    RM_LOGI("nemesis: his rocket landed at %.0f %.0f %.0f (aimed at player %d): %d of this PC's players hurt, %d behind cover", feet[0], feet[1],
            feet[2], seat + 1, hurt, covered);
}

// His rockets, one tick (the host's): pick a player, follow them with the line, lock it, fire.
void NemesisRockets(NemesisFight& f, const NemesisNowView& v, bool armed, double now) {
    const nemfight::RocketStep step = nemfight::Advance(f.rocket, f.tuning, f.act, f.lastAct, armed, now);
    const std::array<float, 3> boss = NemesisAt(v.unit);
    switch (step) {
        case nemfight::RocketStep::None:
            break;
        case nemfight::RocketStep::Drop:
            RM_LOGI("nemesis: his aim at player %d dropped (%s)", f.rocket.seat + 1, f.down ? "on a knee" : "no rockets now");
            f.aimPlayer = 0;
            return;
        case nemfight::RocketStep::Aim: {
            const auto players = NemesisPlayers(v.online);
            if (players.empty()) {
                f.rocket.aim = nemfight::Aim::None;
                f.rocket.nextAt = now + 1.0;
                return;
            }
            const auto& [slot, unit] = players[std::uniform_int_distribution<std::size_t>(0, players.size() - 1)(NemesisRng())];
            f.rocket.seat = slot;
            f.aimPlayer = unit;
            RM_LOGI("nemesis: his line settles on player %d (%.1f s, the last %.1f s locked)", slot + 1, f.tuning.aimSeconds, f.tuning.lockSeconds);
            break;
        }
        case nemfight::RocketStep::Lock:
            break;
        case nemfight::RocketStep::Fire: {
            const float a[3] = {f.from[0], f.from[1], f.from[2]};
            const float b[3] = {f.to[0], f.to[1], f.to[2]};
            const auto hit = engine::CastSegment(a, b, engine::StageMesh::Seen);
            const bool blocked = hit && hit->Blocked();
            const std::array<float, 3> hitAt = blocked ? std::array<float, 3>{hit->hit[0], hit->hit[1], hit->hit[2]} : std::array<float, 3>{};
            const std::array<float, 3> land = nemfight::Landing(f.from, f.to, blocked ? &hitAt : nullptr);
            if (blocked) RM_LOGI("nemesis: his rocket hits cover %.1f m short", std::hypot(f.to[0] - land[0], f.to[2] - land[2]) / 100.0);
            f.blasts = nemwire::NextBlast(f.blasts);
            f.blastAt = {land[0], land[1] - nemfight::kChestHeight, land[2]};
            f.blastSeat = static_cast<std::uint8_t>(std::clamp(f.rocket.seat, 0, 3));
            NemesisBlast(f.tuning, land, f.rocket.seat, now);
            f.aimPlayer = 0;
            return;
        }
    }
    if (f.rocket.aim == nemfight::Aim::None) return;
    // The line: from his gun to the player's chest while it follows them; held where it was once locked.
    if (f.rocket.aim == nemfight::Aim::Aiming && f.aimPlayer) {
        const auto hp = engine::ReadHp(f.aimPlayer);
        if (hp && hp->hp > 0) {
            const std::array<float, 3> target = NemesisAt(f.aimPlayer);
            f.to = nemfight::ChestOf(target);
            f.from = nemfight::GunPoint(boss, target);
        }
    }
}

// The hunt, one tick (the host's, four times a second): lost long enough, or too far, he comes back behind the nearest player,
// out of everyone's view.
void NemesisHunt(NemesisFight& f, const NemesisNowView& v, bool armed, double now) {
    if (now < f.huntCheckAt) return;
    f.huntCheckAt = now + 0.25;
    const auto players = NemesisPlayers(v.online);
    if (players.empty()) return;
    Watchers w;
    for (const auto& [slot, unit] : players) {
        const std::array<float, 3> p = NemesisAt(unit);
        w.players.push_back({p[0], p[1], p[2]});
        w.units.push_back(unit);
    }
    w.views = engine::ReadCameraViews();
    const std::array<float, 3> at = NemesisAt(v.unit);
    const bool seen = NemesisSeen(w, v.online, at.data());
    const double lostFor = f.hunt.lostSince >= 0.0 ? now - f.hunt.lostSince : 0.0;
    const auto [nearestIndex, nearest] = NearestWatcher(w, at.data());
    if (!nemfight::HuntDue(f.hunt, f.tuning, f.act, armed, f.rocket.aim != nemfight::Aim::None, seen, nearest, now)) return;
    const auto& [slot, player] = players[nearestIndex];
    const std::array<float, 3> p = NemesisAt(player);
    float fx = 0.0f, fz = 1.0f;
    if (!PlayerFacing(player, fx, fz)) {
        fx = at[0] - p[0];  // no facing: away from where he was
        fz = at[2] - p[2];
    }
    const rm::MapDef* map = v.online ? OnlineBossMap() : CurrentMap();
    const std::vector<std::array<double, 3>> points = map != nullptr ? map->points : std::vector<std::array<double, 3>>{};
    std::vector<bool> hidden(points.size(), false);
    int candidates = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double d = std::hypot(points[i][0] - p[0], points[i][2] - p[2]);
        if (d < f.tuning.behindNear || d > f.tuning.behindFar || std::fabs(points[i][1] - p[1]) > 300.0) continue;
        const float q[3] = {static_cast<float>(points[i][0]), static_cast<float>(points[i][1]), static_cast<float>(points[i][2])};
        hidden[i] = !NemesisSeen(w, v.online, q);
        ++candidates;
    }
    const int best = nemfight::BehindPoint(f.tuning, points, p, fx, fz, hidden);
    if (best < 0) {
        f.hunt.lastAt = now - f.tuning.huntEvery + 2.0;  // nowhere behind them out of view now: again in 2 s
        static int told = 0;
        if (told++ < 6)
            RM_LOGI("nemesis: the hunt: no spot %.0f-%.0f m behind player %d out of view (%d of %zu points near enough)", f.tuning.behindNear / 100.0,
                    f.tuning.behindFar / 100.0, slot + 1, candidates, points.size());
        return;
    }
    const float dest[3] = {static_cast<float>(points[static_cast<std::size_t>(best)][0]), static_cast<float>(points[static_cast<std::size_t>(best)][1]),
                           static_cast<float>(points[static_cast<std::size_t>(best)][2])};
    const int copies = engine::WarpUnit(v.unit, dest);
    nemfight::Came(f.hunt, now);
    if (copies <= 0) {
        RM_LOGW("nemesis: the hunt: he could not be moved (no position copies)");
        return;
    }
    NotePlaced(v.unit, dest, now, "moved (Nemesis' hunt)");
    f.hunts = nemwire::NextHunt(f.hunts);
    f.huntSeat = static_cast<std::uint8_t>(std::clamp(slot, 0, 3));
    const bool mine = !v.online || player == engine::LocalPlayer();
    const bool split = !v.online && g->run->SeatCount() > 1;
    g->toasts.Push(mine && !split ? "NEMESIS IS BEHIND YOU" : split ? "NEMESIS IS BEHIND PLAYER " + std::to_string(slot + 1) :
                   "NEMESIS IS BEHIND " + online_roster::PlayerLabel(slot));
    RM_LOGI("nemesis: the hunt: %s, %.0f m from the nearest; back %.1f m behind player %d at %.0f %.0f %.0f (%d copies)",
            seen ? "seen" : Fmt("out of sight %.1f s", lostFor).c_str(), nearest / 100.0,
            std::hypot(dest[0] - p[0], dest[2] - p[2]) / 100.0, slot + 1, dest[0], dest[1], dest[2], copies);
}

// Each tick (mod.cpp's Tick, after the boss's phases): his fight where it runs (solo, the online host).
void DriveNemesis(double now) {
    NemesisFight& f = g_nemesis;
    if (f.generation != g->matchGeneration) {
        f = {};
        f.generation = g->matchGeneration;
    }
    if (OnlineArenaOwnsMatch() && !g->onlineWave.isHost) return;  // the guest's PC: DriveOnlineNemesis
    const auto v = NemesisHere();
    if (!v || !v->boss) {
        if (f.host && f.unit) {
            RM_LOGI("nemesis: his fight is over here (act %d, %d knees, %u rockets, %u returns)", f.act + 1, f.knees, f.blasts, f.hunts);
            f.endedAt = now;
        }
        f.host = false;
        f.unit = 0;
        f.rocket = {};
        f.aimPlayer = 0;
        return;
    }
    if (f.unit != v->unit) {
        f.host = true;
        f.unit = v->unit;
        f.introduced = false;
        f.down = false;
        f.knees = 0;
        f.rocket = {};
        f.hunt = {};
        f.aimPlayer = 0;
        f.tuning = nemfight::TuningOf(*v->boss);
        f.lastAct = nemfight::LastAct(*v->boss);
        f.act = -1;
        f.endedAt = -1.0;
    }
    if (GamePaused()) return;
    const int phases = static_cast<int>(v->boss->phases.size());
    const int act = nemfight::ActFromLeft(phases, v->left, v->down);
    f.nightmare = v->online ? (OnlineHostSpecialsSession() != nullptr && OnlineHostSpecialsSession()->Nightmare() != nullptr)
                            : g->run->Nightmare() != nullptr;
    if (!f.introduced) NemesisIntro(f, now, f.nightmare);
    if (act != f.act) {
        const bool first = f.act < 0;
        f.act = act;
        if (!first || act > 0 || !nemfight::ActBanner(f.tuning, act).empty()) NemesisActBegins(f, act, now);
        NemesisSetSpeed(v->unit, nemfight::Enraged(f.tuning, act) ? f.tuning.enrageSpeed : 1.0, v->boss->name, now);
    }
    // A knee: his down for the phase's seconds; held still once it began when his own action did not take (none of his kind);
    // his case at his feet.
    if (v->down && !f.down) {
        f.down = true;
        f.downAt = now;
        f.downUntil = v->downUntil;
        f.downAction = v->downAction;
        f.kneeHeld = false;
        ++f.knees;
        const bool armorGone = nemfight::Armored(f.tuning, act) && !nemfight::Armored(f.tuning, act + 1);
        NemesisNotice(armorGone ? "NEMESIS IS DOWN - HIS ARMOR IS GONE" : "NEMESIS IS DOWN", now, 3.0);
        RM_LOGI("nemesis: knee %d (act %d over), down %.1f s%s", f.knees, act + 1, std::max(0.0, f.downUntil - now), armorGone ? ", his armor gone" : "");
        if (f.tuning.supplyCase) DropNemesisCase(v->unit, f.knees, now);
    } else if (!v->down && f.down) {
        f.down = false;
    }
    if (f.down && !f.kneeHeld && now - f.downAt >= 0.6) {
        f.kneeHeld = true;
        const std::string doing = engine::CurrentActionName(v->unit);
        const std::string downName = f.downAction.substr(0, f.downAction.find('#'));
        if (downName.empty() || doing != downName) {
            HoldStill(v->unit, f.downUntil, "Nemesis' knee");
            RM_LOGI("nemesis: his knee's %s is not running (%s): held still %.1f s", downName.empty() ? "action" : downName.c_str(),
                    doing.empty() ? "no action" : doing.c_str(), std::max(0.0, f.downUntil - now));
        }
    }
    // A player's rocket: his next knee now (the last act has none: it is a hit as any).
    if (f.rocketKnee) {
        f.rocketKnee = false;
        if (!f.down && act < f.lastAct && v->left > 0) {
            const auto hp = engine::ReadHp(v->unit);
            bool went = false;
            if (!v->online) {
                went = BossGoesDown(v->unit, now);
            } else if (hp && hp->hp > 1) {
                went = SafeStore<std::int16_t>(v->unit + re5::off::kHp, 1);  // DriveBossPhases takes him down at his last point
            }
            if (went) g->toasts.Push("The rocket brings him to his knee");
            RM_LOGI("nemesis: player %d's rocket in act %d at %d health: %s", f.rocketSeat + 1, act + 1, hp ? hp->hp : -1,
                    went ? "his next knee now" : "no knee (refused)");
        }
    }
    const auto heldIt = g_held.find(v->unit);
    const bool held = heldIt != g_held.end() && now < heldIt->second.until;
    const auto hp = engine::ReadHp(v->unit);
    const bool armed = !f.down && !held && hp && hp->hp > 1;
    NemesisRockets(f, *v, armed, now);
    NemesisHunt(f, *v, armed, now);
}

// ---- the hooks' share (Outgoing) --------------------------------------------------------------------------------------------
// A hit on him: his armor's share in his armored acts; a player's rocket noted (DriveNemesis takes him to his next knee).
// `byPlayer`: a player's hit; `online`: the online host's boss (either player's hit, `attacker` that player).
double NemesisHitShare(std::uintptr_t enemy, std::uintptr_t attacker, bool byPlayer, bool online, int damage, double now) {
    NemesisFight& f = g_nemesis;
    if (!f.host || !f.unit || enemy != f.unit || f.generation != g->matchGeneration || f.act < 0) return 1.0;
    // A kick or a knife with the launcher in the hands is no rocket (the second read).
    if (byPlayer && f.tuning.rocketKnee && !f.down && f.act < f.lastAct && attacker && !engine::InMeleeAction(attacker)) {
        int seat = 0;
        const rm::WeaponBaseDef* gun = nullptr;
        double heldAt = -100.0;
        std::optional<std::string> held;
        if (online) {
            seat = g_onlineStageCombat.context.SeatFor(attacker);
            if (seat < 0) return 1.0;
            gun = OnlineGunOf(seat, attacker);
            held = gun != nullptr ? std::optional<std::string>(gun->id) : std::nullopt;
            heldAt = g_onlineRocketAt[static_cast<std::size_t>(seat)];
        } else {
            seat = SeatTurn::OfUnit(attacker);
            SeatTurn turn(seat);
            held = EquippedWeaponBaseId();
            gun = held ? g->content->FindWeapon(*held) : nullptr;
            heldAt = LevelSeat().rocketHeldAt;
        }
        const bool rocket = (held && *held == "rocket_launcher") ||
                            cursetoll::RocketHit(now - heldAt < kRocketHitWindow, gun, damage);
        if (rocket && !f.rocketKnee) {
            f.rocketKnee = true;
            f.rocketSeat = seat;
        }
    }
    return nemfight::Armored(f.tuning, f.act) && !f.down ? f.tuning.armorShare : 1.0;
}

// ---- online -----------------------------------------------------------------------------------------------------------------
// Called with the chests and the supply crates (online_stage_engine_runtime.inc): the host sends his fight about three times a
// second and at once on a change; the guest's PC plays it from the newest message. Both PCs grant their own player's case.
void DriveOnlineNemesis(OnlineExperimentalStartup& startup, bool active, double now) {
    NemesisFight& f = g_nemesis;
    if (f.generation != g->matchGeneration) {
        f = {};
        f.generation = g->matchGeneration;
    }
    if (f.epoch != startup.epoch) {
        const std::uint32_t revision = f.grantRevision;
        f.epoch = startup.epoch;
        f.heard = false;
        f.guest = false;
        f.blastSeen = 0;
        f.huntSeen = 0;
        f.aim = {};
        f.aimHeardAt = -1.0;
        f.sequence = 0;
        f.sentAt = -1.0;
        f.grants.clear();
        f.granted.clear();
        f.cases.clear();  // the last arena's (a statue at a reused address is no case of his)
        f.grantRevision = revision + 0x40;  // never one of the last arena's
    }
    if (active) DriveNemesisGrants(now);
    if (!startup.epoch) return;
    if (g->onlineWave.isHost) {
        nemwire::Message m;
        m.epoch = startup.epoch;
        m.players = static_cast<std::uint8_t>(startup.groupPlayers);
        if (f.host && f.unit && f.act >= 0) {
            m.act = static_cast<std::uint8_t>(std::clamp(f.act, 0, static_cast<int>(nemwire::kLastAct)));
            m.down = f.down;
            m.nightmare = f.nightmare;
            if (f.rocket.aim != nemfight::Aim::None) {
                m.aim.state = f.rocket.aim == nemfight::Aim::Locked ? nemwire::State::Locked : nemwire::State::Aiming;
                m.aim.seat = static_cast<std::uint8_t>(std::clamp(f.rocket.seat, 0, 3));
                m.aim.from = f.from;
                m.aim.to = f.to;
            }
            m.blast = f.blasts;
            if (f.blasts) {
                m.blastAt = f.blastAt;
                m.blastSeat = f.blastSeat;
            }
            m.hunts = f.hunts;
            if (f.hunts) m.huntSeat = f.huntSeat;
        } else if (f.endedAt < 0.0 || now - f.endedAt > 2.0) {
            return;  // no fight of his here: nothing sent (a little "no fight" after one)
        }
        const bool changed = !f.sequence || m.act != f.sent.act || m.down != f.sent.down || m.aim.state != f.sent.aim.state ||
                             m.blast != f.sent.blast || m.hunts != f.sent.hunts || m.nightmare != f.sent.nightmare;
        if (!changed && now - f.sentAt < 0.33) return;
        m.sequence = ++f.sequence;
        bool sent = true;
        for (int seat = 1; seat < startup.groupPlayers; ++seat) {
            netprobe::PeerScope select(seat - 1);
            sent &= netprobe::SendNemesis(m);
        }
        if (sent) {
            f.sent = m;
            f.sentAt = now;
        } else {
            static int told = 0;
            if (told++ < 6) RM_LOGW("nemesis: online host: his fight's message %u was not sent", m.sequence);
        }
        return;
    }
    // The guest's PC.
    const auto m = netprobe::LatestNemesis(startup.epoch);
    if (!m || m->act == nemwire::kNoFight) {
        if (f.guest && m) {
            RM_LOGI("nemesis: online guest: the host says his fight is over");
            f.guest = false;
            f.aim = {};
        }
        return;
    }
    if (!f.guest) {
        f.guest = true;
        f.host = false;
        f.act = -1;
        f.nightmare = m->nightmare;
        const rm::MapDef* map = OnlineBossMap();
        if (map != nullptr && map->boss) {
            // His Nightmare's own tuning over his, as the host's run made it (RunController::BeginNightmare: a boss with its own
            // Nightmare always has it).
            rm::MapBoss boss = *map->boss;
            if (const auto* own = f.nightmare ? g->content->economy().nightmare.OwnOf(boss.unit_class) : nullptr) {
                for (const auto& [key, value] : own->tuning) boss.tuning[key] = value;
            }
            f.tuning = nemfight::TuningOf(boss);
            f.lastAct = nemfight::LastAct(boss);
        }
    }
    if (!f.heard) {
        // The first word: his blasts and returns so far were before it (none, at a fight's start).
        f.heard = true;
        f.blastSeen = m->blast;
        f.huntSeen = m->hunts;
    }
    f.unit = OnlineBossCopy();
    if (!f.introduced) NemesisIntro(f, now, f.nightmare);
    if (m->act != f.act) {
        const bool first = f.act < 0;
        f.act = m->act;
        if (!first || f.act > 0 || !nemfight::ActBanner(f.tuning, f.act).empty()) NemesisActBegins(f, f.act, now);
        if (nemfight::Enraged(f.tuning, f.act))
            RM_LOGI("nemesis: online guest: act %d: this PC's copy of him at x%.2f, as the host's", f.act + 1, f.tuning.enrageSpeed);
    }
    // His enraged act's speed on this PC's copy too (2026-12-28, desk next-things-for-online's fixes: only the host's unit had
    // it, so the copy walked and the host's word pulled it along): DriveTraits plays its motions at it, as the host's.
    if (f.unit) {
        const rm::MapDef* bossMap = OnlineBossMap();
        NemesisSetSpeed(f.unit, nemfight::Enraged(f.tuning, f.act) ? f.tuning.enrageSpeed : 1.0,
                        bossMap && bossMap->boss ? bossMap->boss->name : std::string("Nemesis"), now);
    }
    if (m->down && !f.down) {
        ++f.knees;
        NemesisNotice("NEMESIS IS DOWN", now, 3.0);
        RM_LOGI("nemesis: online guest: knee %d (the host's word)", f.knees);
        if (f.tuning.supplyCase) DropNemesisCase(f.unit, f.knees, now);
    }
    f.down = m->down;
    if (m->aim.state != nemwire::State::None) {
        if (f.aim.state == nemwire::State::None) RM_LOGI("nemesis: online guest: his line on P%d", m->aim.seat + 1);
        f.aimHeardAt = now;
    }
    f.aim = m->aim;
    if (nemwire::NewBlast(f.blastSeen, *m)) {
        f.blastSeen = m->blast;
        const std::array<float, 3> mid = {m->blastAt[0], m->blastAt[1] + nemfight::kChestHeight, m->blastAt[2]};
        NemesisBlast(f.tuning, mid, m->blastSeat, now);
    }
    if (nemwire::NewHunt(f.huntSeen, *m)) {
        f.huntSeen = m->hunts;
        g->toasts.Push(m->huntSeat == startup.ownRunSeat ? "NEMESIS IS BEHIND YOU" :
                       "NEMESIS IS BEHIND " + online_roster::PlayerLabel(m->huntSeat));
        RM_LOGI("nemesis: online guest: he came back behind P%d (the host's word)", m->huntSeat + 1);
    }
}

// ---- the line (the draw pass) -----------------------------------------------------------------------------------------------
// His red line on every view: from his gun to where it points; brighter and blinking once locked.
void DrawNemesisLaser() {
    const NemesisFight& f = g_nemesis;
    if (f.generation != g->matchGeneration || !g->match.inMatch) return;
    std::array<float, 3> from{}, to{};
    bool locked = false;
    if (f.host && f.unit && f.rocket.aim != nemfight::Aim::None) {
        from = f.from;
        to = f.to;
        locked = f.rocket.aim == nemfight::Aim::Locked;
    } else if (f.guest && f.aim.state != nemwire::State::None && Now() - f.aimHeardAt < 1.0) {
        from = f.aim.from;
        to = f.aim.to;
        locked = f.aim.state == nemwire::State::Locked;
    } else {
        return;
    }
    const auto views = engine::ReadCameraViews();
    if (views.empty()) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const double now = Now();
    const float blink = locked ? 0.65f + 0.35f * static_cast<float>(std::sin(now * 30.0)) : 1.0f;
    const ImU32 core = locked ? IM_COL32(255, 40, 30, static_cast<int>(255 * blink)) : IM_COL32(255, 70, 50, 190);
    const ImU32 glow = locked ? IM_COL32(255, 30, 20, static_cast<int>(90 * blink)) : IM_COL32(255, 50, 40, 60);
    constexpr int kSteps = 32;
    for (const engine::CameraView& cam : views) {
        const bool region = cam.region[2] > cam.region[0] && cam.region[3] > cam.region[1];
        const float x0 = region ? static_cast<float>(cam.region[0]) : 0.0f;
        const float y0 = region ? static_cast<float>(cam.region[1]) : 0.0f;
        const float w = region ? static_cast<float>(cam.region[2] - cam.region[0]) : display.x;
        const float h = region ? static_cast<float>(cam.region[3] - cam.region[1]) : display.y;
        if (views.size() > 1 && !region) continue;
        const rm::screenfx::Mat4 viewProj =
            rm::screenfx::Multiply(rm::screenfx::LookAtRH(cam.eye, cam.target, cam.up),
                                   rm::screenfx::PerspectiveFovRH(cam.fov, cam.aspect, cam.nearPlane, cam.farPlane));
        list->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
        // The line in short pieces, so a part behind the camera leaves the rest drawn.
        std::vector<ImVec2> run;
        const auto flush = [&] {
            if (run.size() >= 2) {
                list->AddPolyline(run.data(), static_cast<int>(run.size()), glow, ImDrawFlags_None, locked ? 9.0f : 6.0f);
                list->AddPolyline(run.data(), static_cast<int>(run.size()), core, ImDrawFlags_None, locked ? 3.0f : 1.8f);
            }
            run.clear();
        };
        for (int n = 0; n <= kSteps; ++n) {
            const float t = static_cast<float>(n) / kSteps;
            const float p[3] = {from[0] + (to[0] - from[0]) * t, from[1] + (to[1] - from[1]) * t, from[2] + (to[2] - from[2]) * t};
            const auto s = rm::screenfx::Project(viewProj, p, w, h);
            if (!s) {
                flush();
                continue;
            }
            run.push_back(ImVec2(s->x + x0, s->y + y0));
        }
        flush();
        const float end[3] = {to[0], to[1], to[2]};
        if (const auto s = rm::screenfx::Project(viewProj, end, w, h)) list->AddCircleFilled(ImVec2(s->x + x0, s->y + y0), locked ? 6.0f : 4.0f, core);
        list->PopClipRect();
    }
}
