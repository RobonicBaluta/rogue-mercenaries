// The new enemies online (2026-12-23, desk new-enemies-online, the "Online: the same run as solo" workshop's X: "Shield, Bomber,
// Brute, Runner and Leech variants, plaga forms, the Shrieker, the Executioner, mods-folder enemies and big ones breaking in,
// copied to the partner's PC"). The plain rules are online_new_enemies.h's; here the game's side, in mod.cpp below DriveTraits:
// - what this PC holds of them (TickOnlineEnemyLoads), sent with each readiness pulse (netprobe::SetLocalEnemyLoads);
// - what the vote settled for the next arena (SetOnlineNextExtras), which UpdatePreloads and UpdateModRedirects load;
// - the host's verdict on each spawn (OnlineNewEnemyVerdict) and its heartbeat's units block (HostUnits);
// - the guest's copies of the host's variants, mod enemies and break-ins (DriveGuestTraits).

online_new_enemies::Extras g_heldEnemyLoads;  // what this PC holds now (TickOnlineEnemyLoads)
bool g_heldEnemyLoadsKnown = false;
double g_heldEnemyLoadsAt = -1.0;

// Four times a second while online: each class an arena's extras can name whose archive is in memory here, each variant whose
// weapon is (every form the game may turn it into), and the mods folder enemy whose look the loads read. Logged when it changes.
void TickOnlineEnemyLoads(double now) {
    const bool online = OnlineArenaOwnsMatch() || (g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6);
    if (!online || !g->content || !resources::Available()) {
        if (g_heldEnemyLoadsKnown) {
            g_heldEnemyLoadsKnown = false;
            netprobe::SetLocalEnemyLoads(std::nullopt);
        }
        return;
    }
    if (g_heldEnemyLoadsKnown && now - g_heldEnemyLoadsAt < 0.25 && now >= g_heldEnemyLoadsAt) return;
    g_heldEnemyLoadsAt = now;
    const std::set<std::string> loaded = resources::LoadedArchiveNames();
    const auto has = [&loaded](std::string name) {
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return loaded.count(name) != 0;
    };
    const auto modWorn = static_cast<std::uint8_t>(online_new_enemies::ModIndex(*g->content, g_wornEnemyMod));
    // Project Bingo's parts in memory here, while RE5's enemy message carries the mod's own classes (online_bingo.inc).
    std::uint8_t bingo = 0;
    if (director::AnnouncedClassesReady())
        for (const std::uint8_t bit : {online_bingo::kCult, online_bingo::kSisters, online_bingo::kGiant})
            if (bingounits::InMemory(online_bingo::PartOf(bit))) bingo = static_cast<std::uint8_t>(bingo | bit);
    // The Kijuju looks this PC dresses the host's copies in (majini_look.h "A look online"): the host marks them only then. The
    // receiver's rule (director.cpp LookHeldHere: a look's archive counts with its fighter's, as resources::ArchiveLoaded), read
    // from this tick's list.
    const std::uint8_t looks = DressedLooks(director::AnnouncedClassesReady(), [&](const char* look) {
        const char* fighter = LookFighter(look);
        const bool fighterHeld = fighter != nullptr && has(fighter);
        return LookHeld{director::LookTableReady(look), fighterHeld && has(look), fighterHeld};
    });
    const online_new_enemies::Extras held = online_new_enemies::Held(
        *g->content, [&](const std::string& cls) { return cls == "uEm10" || has(cls); },
        [&](std::int64_t arm) {
            if (arm <= 0xFFFF || arm > 0xFFFFFFFF) return false;
            for (const std::uint32_t id : MajiniArmForms(static_cast<std::uint32_t>(arm))) {
                const std::string name = resources::ClassNameById((id >> 16) << 24 | (id & 0xFFFFu) << 8);
                if (name.empty() || !has(name)) return false;
            }
            return true;
        },
        modWorn, bingo, looks);
    if (!g_heldEnemyLoadsKnown || !(held == g_heldEnemyLoads))
        RM_LOGI("online new enemies: this PC holds %s", online_new_enemies::Line(*g->content, held).c_str());
    g_heldEnemyLoads = held;
    g_heldEnemyLoadsKnown = true;
    netprobe::SetLocalEnemyLoads(held);
}

// The vote settled the next arena (the host's run, the guest's view of it): its extras go with the next loads on this PC.
void SetOnlineNextExtras(std::uint64_t epoch, int stage, const online_new_enemies::Extras& extras) {
    if (g_onlineNextExtras && g_onlineNextExtras->epoch == epoch && g_onlineNextExtras->stage == stage && g_onlineNextExtras->extras == extras)
        return;
    g_onlineNextExtras = OnlineNextExtras{epoch, stage, extras};
    RM_LOGI("online new enemies: %s: the next arena (%s) brings %s", g->onlineWave.isHost ? "host" : "guest", online_maps::Name(stage),
            online_new_enemies::Line(*g->content, extras).c_str());
}

// The host's verdict on one spawn of arena `epoch`: the guest's word counts from its first pulse after the arena's first ask
// (the one before may be the last map's).
online_new_enemies::Verdict OnlineNewEnemyVerdict(std::uint64_t epoch, double now, const std::string& cls, int plaga, const std::string& variant) {
    // The guest's PC says what it holds every second (its readiness pulse); one that said nothing for this arena in 5 s (no
    // loads in its pulses: its resources unread) gets none of the new enemies from elsewhere, rather than a wait without end.
    constexpr double kWaitMost = 5.0;
    static std::uint64_t seenEpoch = 0;
    static netprobe::ArenaExchangeStatus::LoadSerials serialAtStart{};
    static double firstAsk = 0.0;
    static bool toldSilent = false;
    const netprobe::ArenaExchangeStatus status = netprobe::GetArenaExchangeStatus();
    if (seenEpoch != epoch) {
        seenEpoch = epoch;
        serialAtStart = status.loadSerials;
        firstAsk = now;
        toldSilent = false;
    }
    const bool fresh = status.FreshLoadsSince(serialAtStart);
    auto verdict = online_new_enemies::Gate(*g->content, g_heldEnemyLoadsKnown ? g_heldEnemyLoads : online_new_enemies::Extras{}, status.peerLoads,
                                            fresh, online_new_enemies::StageClasses(*g->content, CurrentMapKey()), cls, plaga, variant);
    if (verdict.wait && (now - firstAsk > kWaitMost || now < firstAsk)) {
        verdict.wait = false;
        if (!toldSilent) {
            toldSilent = true;
            RM_LOGW("online new enemies: host: the partner's PC said nothing of what it holds in %.0f s of this arena; enemies from other "
                    "maps are left out of it", kWaitMost);
        }
    }
    return verdict;
}

// The host's live variants, mods folder enemies and big ones breaking in for its heartbeat: each one's network id, its variant,
// its mod, whether it breaks in and its class's name. At most ArenaUnits::kMax (the rest are said in the log).
netprobe::ArenaUnits HostUnits() {
    netprobe::ArenaUnits out;
    int over = 0;
    for (const auto& [unit, t] : g_traits) {
        if (t.remote || t.dead || t.champion || !t.netId) continue;
        const int variant = t.variant.empty() ? -1 : online_new_enemies::VariantIndex(*g->content, t.variant);
        const int mod = t.mod.empty() ? 0 : online_new_enemies::ModIndex(*g->content, t.mod);
        if (variant < 0 && !mod && !t.breakIn) continue;
        const auto hp = engine::ReadHp(unit);
        if (!hp || hp->hp <= 0) continue;
        if (std::any_of(out.list.begin(), out.list.begin() + out.count, [&](const netprobe::ArenaUnit& o) { return o.enemy == t.netId; })) continue;
        if (out.count >= netprobe::ArenaUnits::kMax) {
            ++over;
            continue;
        }
        out.list[out.count++] = {t.netId, static_cast<std::uint8_t>(variant + 1), static_cast<std::uint8_t>(mod), t.breakIn,
                                 t.breakIn ? t.kind : std::uint8_t{0}};
    }
    static int told = 0;
    if (over && told++ < 6)
        RM_LOGW("online new enemies: host: %d more alive than the heartbeat carries (%zu); the guest sees the first", over, netprobe::ArenaUnits::kMax);
    return out;
}

// The guest's copies (remote TraitStates): each enemy the heartbeat lists, found here by its network id, takes its variant's
// and mod's numbers as the host's (its size once, its speed, a Bomber's blast and a volatile one's on this PC's player, a Leech's
// and a vampiric one's hits on this player healing the host's), its banner (BREAKS IN) and the mod's credit, once a match. Its
// health, regeneration, armor and calls are the host's.
std::uint64_t g_guestTraitsGeneration = 0;
std::set<std::string> g_guestModsCredited;  // this match's mods whose credit was shown
// This match's copies already made (this PC's enemy, the host's id): one dropped from g_traits at a health read of 0 while the
// host keeps it alive is not sized or announced again.
std::set<std::pair<std::uintptr_t, std::uint16_t>> g_guestTraitsDone;

void DriveGuestTraits(double now) {
    if (g_guestTraitsGeneration != static_cast<std::uint64_t>(g->matchGeneration)) {
        g_guestTraitsGeneration = static_cast<std::uint64_t>(g->matchGeneration);
        g_guestModsCredited.clear();
        g_guestTraitsDone.clear();
    }
    // A copy whose unit now carries another enemy's id is dropped (as DriveGuestElites drops an elite's).
    for (auto it = g_traits.begin(); it != g_traits.end();) {
        const auto id = static_cast<std::uint16_t>(ReadOr<std::uint32_t>(it->first + 0xD80, 0) & 0xFFFFu);
        const bool reused = it->second.remote && !it->second.champion && it->second.netId && !it->second.dead && id != 0 && id != it->second.netId;
        it = reused ? g_traits.erase(it) : std::next(it);
    }
    const auto hud = OnlineCombatHud();
    if (!hud || !hud->units || !hud->units->count) return;
    std::map<std::uint16_t, std::uintptr_t> here;  // network id -> this PC's enemy
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0) continue;
        if (const auto id = static_cast<std::uint16_t>(ReadOr<std::uint32_t>(e.object + 0xD80, 0) & 0xFFFFu)) here[id] = e.object;
    }
    const auto& eco = g->content->economy();
    for (std::size_t i = 0; i < hud->units->count; ++i) {
        const netprobe::ArenaUnit& u = hud->units->list[i];
        const auto found = here.find(u.enemy);
        if (found == here.end()) continue;  // not here yet
        const std::uintptr_t unit = found->second;
        if (const auto it = g_traits.find(unit); it != g_traits.end() && (it->second.champion || it->second.netId == u.enemy)) continue;
        if (!g_guestTraitsDone.insert({unit, u.enemy}).second) continue;
        ResetTraitsFor(g->matchGeneration);
        TraitState t;
        t.remote = true;
        t.netId = u.enemy;
        t.breakIn = u.breakIn;
        t.kind = u.kind;
        t.bornAt = t.lastHurt = now;
        const auto& classes = eco.champions.classes;
        t.name = u.kind && u.kind <= classes.size() ? classes[u.kind - 1u].name : std::string("enemy");
        if (u.variant && u.variant <= eco.variants.kinds.size() && u.variant <= online_new_enemies::kMaxVariants) {
            const auto& k = eco.variants.kinds[u.variant - 1u];
            t.variant = k.id;
            t.name = k.name;
            t.speed *= k.speed;
            t.vampiric = k.vampiric_heal;
            t.blast = t.lightBlast = k.blast;
            if (k.scale != 1.0) ScaleUnitSize(unit, k.scale);
            NoteNewEnemy("variant:" + k.id);  // NEW on this PC's profile (2026-12-28 p-new)
        }
        const auto* mod = online_new_enemies::ModOf(*g->content, u.mod);
        if (mod != nullptr) {
            ApplyModNumbers(t, *mod);
            t.affixes.insert(mod->affixes.begin(), mod->affixes.end());
            NoteNewEnemy("mod:" + mod->id);
        }
        ApplyTraitAffixes(t, unit, 0);
        UnitPosition(unit, t.at);
        const bool worn = mod != nullptr && g_wornEnemyMod == mod->id;
        if (t.breakIn) {
            std::string banner = Upper(Plain(t.name)) + " BREAKS IN";
            if (mod != nullptr && !mod->author.empty()) banner += " - MOD BY " + Upper(Plain(mod->author));
            OnlinePickupNotice(banner, now);
            if (mod != nullptr && !mod->line.empty()) g->toasts.Push(mod->line);
        }
        if (mod != nullptr && g_guestModsCredited.insert(mod->id).second && !t.breakIn)
            g->toasts.Push(mod->name + ": mod by " + mod->author + (worn ? "." : " (its look is not in your mods folder)."));
        RM_LOGI("online new enemies: guest: the host's enemy %u is %s here (unit %08X)%s%s%s%s (speed x%.2f%s%s)", static_cast<unsigned>(u.enemy),
                t.name.c_str(), static_cast<unsigned>(unit), t.variant.empty() ? "" : (", variant " + t.variant).c_str(),
                mod != nullptr ? (", mod " + mod->id + (worn ? "" : " (not in this PC's mods folder: its base's look)")).c_str() : "",
                t.breakIn ? ", breaking in" : "", t.affixes.empty() ? "" : (", " + AffixList(t.affixes)).c_str(), t.speed,
                t.blast ? ", blows up" : "", t.vampiric > 0.0 ? ", heals from its hits" : "");
        g_traits[unit] = std::move(t);
    }
}

// NEW online (2026-12-28, desk next-things-for-online p-new: "each PC marks its own profile from the enemy lists online already
// sends"): solo's card the first time this profile meets a kind (NoteNewEnemy). Each PC reads the enemies standing here twice a
// second: a kind with a note (the Executioner, the Shrieker, the Chainsaw Majini, the big ones) by its class, a plaga form by its
// own unit once it is out. Variants, mods folder enemies and Project Bingo's are noted where each PC names them (RegisterTraits
// on the host, DriveGuestTraits on the guest, BingoUnitMade on both). A kind met before marks nothing (MeetEnemy).
struct OnlineMetScan {
    int generation = -1;
    double next = 0.0;
    std::set<std::uintptr_t> read;  // units whose class was read this match
};
OnlineMetScan g_onlineMet;
void NoteOnlineMetEnemies(double now) {
    if (g_onlineMet.generation != g->matchGeneration) g_onlineMet = OnlineMetScan{g->matchGeneration};
    if (now < g_onlineMet.next) return;
    g_onlineMet.next = now + 0.5;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || !g_onlineMet.read.insert(e.object).second) continue;
        // A Kijuju look reads as the Majini it fights as: its own note by the table it wears (2026-12-28, online too).
        const char* look = director::LookOf(e.object);
        std::string key = look != nullptr ? std::string(look) : engine::ClassName(e.object);
        if (key.empty()) continue;
        for (const int type : {1, 2, 4, 8})
            if (const char* plaga = PlagaClass(type); plaga != nullptr && key == plaga) key = "plaga:" + std::to_string(type);
        NoteNewEnemy(key);
    }
}
