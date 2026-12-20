// Nightmare bosses in the game (the Boss Alternative workshop, desk boss-alternative, answered 2026-12-17; rm/nightmare.h): a
// boss arena's second option, the boss with its own difficulty or a mutator. The core plans it (RunController::Nightmare: its
// name, mutators, own difficulty; the director brings its second boss, crew, escort and hunter as the boss's adds); here, in
// the game: its traits (speed, last stand's enrage, vampiric's heals: TraitState), its burning hits and the clone's lighter
// ones, the clone's tint, the one left going faster once the other fell, the crew's ammo on Aheri's deck, the boss bar's
// title and the second boss's own bar. Offline runs only (the core never plans one online). Included in mod.cpp below
// DriveTraits.

struct NightmareFight {
    int generation = -1;
    int arena = -1;
    std::uintptr_t boss = 0;    // the Nightmare boss
    std::uintptr_t second = 0;  // its second boss (Jill's clone, the second Popokarimu)
    std::string secondName;
    bool bossFell = false, secondFell = false;
    double secondFellAt = -1.0;
    bool secondGone = false;  // its second never came (written off): the boss goes faster in its place
    std::set<std::uintptr_t> crew;  // its crew alive (their deaths give ammo where the crew does)
    int crewDeaths = 0;
    // Its scenes (boss_holds.h: kBossScenes, U-8's fall and grenade; a player in one of its events or on the floor from its
    // hit; U-8 out of reach, U8Away): the others held still.
    struct Held {
        bool stood = false;         // held still at the last tick
        double inAir = 0.0;         // off the ground this long (SceneHold::LetLand; game time)
        double sinceFree = 1.0e9;   // since the last try to make it let go of a player (game time)
        int freeTries = 0;
    };
    BossSceneHold scene;
    std::map<std::uintptr_t, Held> sceneHeld;  // held now: their hits on players are taken away
    std::array<double, 4> sinceBossHit{1.0e9, 1.0e9, 1.0e9, 1.0e9};  // the boss's last hit on each human player (game time)
    std::string sceneWhat;               // what began this hold, for its end's line
    double sceneFrom = -1.0;
    double sceneTickAt = -1.0;           // the last tick's time (the hold counts game time: none while paused)
    int sceneHits = 0;                   // hits taken away this hold
    int sceneFreed = 0, sceneStopped = 0;  // grabs let go, attacks ended this hold
    int scenesLogged = 0;
    std::set<std::string> cameraSeen;    // the event camera on outside a known scene (logged once each)
};
NightmareFight g_nightmareFight;

// Jill's clone as Jill's partner (jill_pair.h; the Nightmare Jill workshop, desk nightamare-jill, answered 2026-12-18): her own
// tuning (EconomyConfig::Nightmare::Own::second_tuning) drives her as the gunner, with Jill's flinch rule, and the two Jills'
// team moves. DriveJillClone, below.
struct JillClone {
    std::uintptr_t unit = 0;
    int generation = -1;
    std::string last, jillLast;  // her action and Jill's at the last tick
    unsigned picks = 0;
    jillpair::GunnerState gunner;
    // One in armor_every of her attacks cannot be broken (hooks SetCloneArmor).
    bool armoured = false;
    int attacks = 0, armouredAttacks = 0;
    // The last hit on her (Outgoing: CloneHitTaken).
    double hitAt = -1.0e9;
    bool hitExplosive = false;
    // A reel turned into a roll at most every roll_every; a big burst (kBossFlinchShare of her health in one action) reels her.
    double lastShrugRoll = -1.0e9;
    int shrugs = 0, shrugRolls = 0, armourRefusals = 0, grabRefusals = 0;
    int flinchAction = -2, hpAtStart = -1;
    double flinchCooldownUntil = 0.0, forcedAt = -1.0e9;
    // A roll aside from a held aim; the jump down from above.
    double aimSince = -1.0;
    bool aimHandled = false;
    double upSince = -1.0, nextJumpDown = 0.0;
    // A burst asked for: ReadyBgn begun, Fire once she is in Ready.
    bool fireQueued = false;
    double fireQueuedAt = -1.0;
    const char* fireWhy = "";
    // A run to a point (far from her player, rushing who hurt Jill, the pincer), then a burst.
    bool running = false;
    int runWhy = 0;  // 0 closing in, 1 she covers Jill, 2 the pincer
    double runFrom = 0.0, runUntil = 0.0;
    std::uintptr_t runAt = 0;  // the player she runs at or around
    // Who she fights (the split; for a while the player she covers Jill against: Jill's hitter, Jill's player).
    std::uintptr_t target = 0, targetWritten = 0, jillTargetWritten = 0;
    std::uintptr_t focusOn = 0;
    double focusUntil = 0.0;
    double nextRunTry = 0.0;  // a refused run is tried again after a second
    // The team moves.
    double nextCover = 0.0, nextGuard = 0.0, nextPincer = 0.0;
    jillpair::Crossfire cross;
    jillpair::Finisher finisher;
    jillpair::Split split;
    int lines = 0, oftenLines = 0;  // move lines logged (the frequent ones capped apart)
    double nextSummary = 0.0;
};
JillClone g_jillClone;

const rm::RunController::NightmareView* NightmareNowOffline() {
    if (!g->run->HasActiveRun() || OnlineArenaOwnsMatch()) return nullptr;
    return g->run->Nightmare();
}

// A new match or arena starts a new fight.
NightmareFight& NightmareFightNow() {
    NightmareFight& f = g_nightmareFight;
    const int arena = g->run->HasActiveRun() ? g->run->state().arena_index : -1;
    if (f.generation != g->matchGeneration || f.arena != arena) {
        f = {};
        f.generation = g->matchGeneration;
        f.arena = arena;
    }
    return f;
}

// Also after the arena (its fall still playing while the results come: TameAddDeaths).
std::uintptr_t NightmareSecondEver() {
    if (!g->run->HasActiveRun() || OnlineArenaOwnsMatch()) return 0;
    return NightmareFightNow().second;
}

std::uintptr_t NightmareSecondUnit() {
    if (NightmareNowOffline() == nullptr) return 0;
    const NightmareFight& f = NightmareFightNow();
    return f.secondFell ? 0 : f.second;
}

// Its tint (rm EconomyConfig::Nightmare::Own::second_tint: Jill's clone wears one, so the two are told apart).
bool NightmareTinted(std::uintptr_t unit) {
    const auto* view = NightmareNowOffline();
    return unit != 0 && view != nullptr && view->own != nullptr && view->own->second_tint && unit == NightmareSecondUnit();
}

// The traits of a Nightmare boss (or its second): its mutators' speed and enrage and heals, as a champion boss's are.
void NightmareTraits(std::uintptr_t unit, const rm::RunController::NightmareView& view, const std::string& name, double now) {
    ResetTraitsFor(g->matchGeneration);
    TraitState t;
    const auto old = g_traits.find(unit);
    if (old != g_traits.end()) t = old->second;  // a variant's or a mod's numbers first (none on a boss today)
    t.name = name;
    t.nightmare = true;
    t.bornAt = now;
    t.lastHurt = now;
    t.speed *= view.speed;
    t.enrageAt = view.enrage_at;
    t.enrageSpeed = view.enrage_speed;
    if (view.vampiric) t.vampiric = std::max(t.vampiric, g->content->economy().elites.vampiric_heal);
    UnitPosition(unit, t.at);
    g_traits[unit] = std::move(t);
}

void RegisterNightmareUnit(std::uintptr_t unit, const rm::SpawnRequest& r, double now, int health) {
    const auto* view = NightmareNowOffline();
    if (!unit || view == nullptr) return;
    NightmareFight& f = NightmareFightNow();
    if (r.boss) {
        f.boss = unit;
        NightmareTraits(unit, *view, view->name, now);
        std::string chips;
        for (const std::string& m : view->mutators) chips += (chips.empty() ? "" : ", ") + m;
        g->notice = Upper(Plain(view->name));
        g->noticeUntil = now + 4.0;
        g->toasts.Push(Plain(view->name) + ": " + Plain(view->text));
        RM_LOGI("nightmare: %s (%s %08X, health %d)%s%s, speed x%.2f%s%s%s", view->name.c_str(), r.unit_class.c_str(),
                static_cast<unsigned>(unit), health, view->own != nullptr ? ", its own difficulty" : "",
                chips.empty() ? "" : (", " + chips).c_str(), view->speed,
                view->enrage_at > 0.0 ? (", last stand under " + std::to_string(static_cast<int>(view->enrage_at * 100.0)) + "%").c_str() : "",
                view->burning ? ", burning hits" : "", view->vampiric ? ", vampiric" : "");
        return;
    }
    if (r.second_boss) {
        f.second = unit;
        f.secondName = r.break_in_name;
        NightmareTraits(unit, *view, r.break_in_name, now);
        g->notice = Upper(Plain(r.break_in_name)) + " JOINS THE FIGHT";
        g->noticeUntil = now + 4.0;
        RM_LOGI("nightmare: its second boss %s (%s %08X, health %d)%s", r.break_in_name.c_str(), r.unit_class.c_str(),
                static_cast<unsigned>(unit), health,
                view->own != nullptr && view->own->second_damage != 1.0
                    ? (", its hits x" + std::to_string(view->own->second_damage).substr(0, 4)).c_str() : "");
        return;
    }
    if (r.crew) {
        f.crew.insert(unit);
        static int logged = 0;
        if (logged++ < 6) RM_LOGI("nightmare: its crew %s %08X (%zu out)", r.unit_class.c_str(), static_cast<unsigned>(unit), f.crew.size());
    }
}

// A hit on a player by the Nightmare or its second (IncomingImpl, the player's turn): the clone's hits are lighter, a
// burning Nightmare's set the player on fire as an incendiary elite's do (DriveElites burns them).
void NightmareHitPlayer(std::uintptr_t attacker, std::uintptr_t player, int seat, double now, double& multiplier) {
    const auto* view = NightmareNowOffline();
    if (attacker == 0 || view == nullptr || multiplier <= 0.0) return;
    NightmareFight& f = NightmareFightNow();
    // The clone's gun's and its shots' hits are hers too (hooks HitComesFrom: attached to her, or their owner chain).
    const bool second = HitComesFrom(attacker, f.second);
    const bool boss = !second && attacker == f.boss;
    if (const int slot = boss && player ? engine::HumanPlayerSlot(player) : -1; slot >= 0 && slot < static_cast<int>(f.sinceBossHit.size())) {
        f.sinceBossHit[static_cast<std::size_t>(slot)] = 0.0;  // the fall after it: KnockedDownByBoss
    }
    if (!second && !boss) return;
    // Set-up and finisher: the clone's kick landed on this human player (Jill comes in as they are up again: DriveJillClone).
    const int human = player ? engine::HumanPlayerSlot(player) : -1;
    if (second && human >= 0 && attacker == f.second && attacker == g_jillClone.unit &&
        engine::CurrentActionName(attacker) == "cEm83ActAtckKick") {
        g_jillClone.finisher = jillpair::Finisher{human, now, false};
    }
    if (second && view->own != nullptr && view->own->second_damage > 0.0 && view->own->second_damage != 1.0) {
        multiplier *= view->own->second_damage;
        static int logged = 0;
        if (logged++ < 3) RM_LOGI("nightmare: %s's hit x%.2f", f.secondName.c_str(), view->own->second_damage);
    }
    if (view->burning && seat >= 0 && seat < static_cast<int>(g_playerElements.size())) {
        PlayerElementState& st = g_playerElements[static_cast<std::size_t>(seat)];
        if (now >= st.burnUntil) st.nextBurn = now + 0.5;
        st.burnUntil = std::max(st.burnUntil, now + g->content->economy().nightmare.burn_seconds);
        static int logged = 0;
        if (logged++ < 3) RM_LOGI("nightmare: a burning hit on player %d (%.0f s)", seat + 1, g->content->economy().nightmare.burn_seconds);
    }
}

// The boss bar's words: the Nightmare's name and mutators; its second boss's own bar under it.
NightmareBarsView NightmareBars() {
    NightmareBarsView out;
    const auto* view = NightmareNowOffline();
    if (view == nullptr) return out;
    out.title = Upper(Plain(view->name));
    for (const std::string& m : view->mutators) out.title += "   " + Upper(Plain(m));
    const NightmareFight& f = NightmareFightNow();
    if (f.second != 0 && !f.secondFell) {
        if (const auto hp = engine::ReadHp(f.second); hp && hp->max > 0 && hp->hp > 0) {
            out.second = true;
            out.secondShare = static_cast<float>(std::clamp(static_cast<double>(hp->hp) / hp->max, 0.0, 1.0));
            out.secondName = Upper(Plain(f.secondName));
        }
    }
    out.bossStanding = g->boss.unit != 0 && !f.bossFell;
    return out;
}

// One fell, the other goes on faster (EconomyConfig::Nightmare::Own::left_speed: Jill and her clone).
void NightmareOneLeft(std::uintptr_t left, const std::string& name, const std::string& fallen, double now) {
    const auto* view = NightmareNowOffline();
    const double speed = view != nullptr && view->own != nullptr ? view->own->left_speed : 1.0;
    RM_LOGI("nightmare: %s fell, %s fights on%s", fallen.c_str(), name.c_str(),
            speed > 1.0001 ? (" x" + std::to_string(speed).substr(0, 4) + " faster").c_str() : "");
    if (!left || !(speed > 1.0001)) return;
    const auto it = g_traits.find(left);
    if (it == g_traits.end()) return;
    it->second.alone = speed;
    g->notice = Upper(Plain(name)) + " IS ENRAGED";
    g->noticeUntil = now + 3.0;
}

double NightmareLastFall(double bossDiedAt, double now) {
    if (NightmareNowOffline() == nullptr) return bossDiedAt;
    const NightmareFight& f = NightmareFightNow();
    if (f.second == 0) return bossDiedAt;
    if (f.secondFell) return std::max(bossDiedAt, f.secondFellAt);
    return g->run->NightmareSecond() == rm::Director::SecondBoss::Fallen ? std::max(bossDiedAt, now) : bossDiedAt;
}

// The enemy whose event a player is in (0: none, a plain action of the player's own).
std::uintptr_t EventGrabber(std::uintptr_t player) {
    const auto action = player ? ReadOr<std::uintptr_t>(player + re5::off::kPlayerAction, 0) : 0;
    if (!action) return 0;
    const std::string name = engine::ClassName(action);
    return name.empty() || name.rfind("cPlAction_", 0) == 0 ? 0 : HoldGrabber(action, player);
}

// A Licker's tongue back in its mouth (a unit of its own: it strikes while the Licker is held). False when it is in already.
bool PullTongueBack(std::uintptr_t licker) {
    const auto tongue = ReadOr<std::uintptr_t>(licker + re5::off::kLickerTongue, 0);
    if (!tongue || engine::ClassName(tongue) != "uEm32::Tongue" || engine::CurrentActionName(tongue) == "cEm32TongueActWait") return false;
    const auto ids = engine::ActionIdsOf(tongue, "cEm32TongueActWait");
    return !ids.empty() && engine::StartPartAction(tongue, ids.front(), "cEm32TongueActWait");
}

// One enemy of the fight through the Nightmare's scene (boss_holds.h SceneHoldFor); `grabbed` is the player in its grab (0: none),
// `dt` the game time since the last tick.
void HoldInScene(NightmareFight& f, std::uintptr_t unit, std::uintptr_t grabbed, double now, double dt) {
    NightmareFight::Held& h = f.sceneHeld[unit];
    const std::string cls = engine::ClassName(unit), action = engine::CurrentActionName(unit);
    const bool licker = cls == "uEm32";
    const bool offGround = licker && (ReadOr<std::uint32_t>(unit + re5::off::kLickerState, 0) & re5::off::kLickerOffGround) != 0;
    h.inAir = offGround ? h.inAir + dt : 0.0;
    h.sinceFree += dt;
    const SceneHold step = SceneHoldFor(cls, action, grabbed != 0, offGround, h.inAir, h.stood, h.sinceFree);
    h.stood = step == SceneHold::Still || step == SceneHold::StopMove;
    if (step == SceneHold::LetGo && h.freeTries < 4 && h.sinceFree >= 0.5) {
        // A Licker as the game frees a tongue's victim (0x00888C90): its hurt action, whose flag ends the player's event. Any other
        // thrown off as Iron Grip does it.
        const std::string held = grabbed ? engine::CurrentActionName(grabbed) : std::string();
        const bool freed = licker ? StartActionSpec(unit, "cEm32ActDmgS") : ThrowOffGrabber(grabbed, unit);
        if (licker) PullTongueBack(unit);
        h.sinceFree = 0.0;
        ++h.freeTries;
        if (f.sceneFreed++ < 4) {
            RM_LOGI("nightmare: %s %08X had someone in %s (the player in %s): made to let go (%s)", cls.c_str(), static_cast<unsigned>(unit),
                    action.c_str(), held.empty() ? "-" : held.c_str(), freed ? "ok" : "REFUSED");
        }
    }
    if (!h.stood) return;
    h.freeTries = 0;
    if (licker) {
        const bool stopped = step == SceneHold::StopMove && StartActionSpec(unit, "cEm32ActWait");
        const bool tongue = PullTongueBack(unit);
        if ((stopped || tongue) && f.sceneStopped++ < 4) {
            RM_LOGI("nightmare: uEm32 %08X held in %s%s%s", static_cast<unsigned>(unit), action.c_str(), stopped ? ": ended" : "",
                    tongue ? ", its tongue pulled back in" : "");
        }
    }
    HoldStill(unit, now + 0.2, "the Nightmare's scene");
}

// The Nightmare's scenes (Discord #bug-reports "Nightmare U8 Cinematics", MrPatriot, 2026-12-17: "They don't stop the Lickers,
// so they can kill you mid-scene when you drop U8's leg or hurt him"). The campaign's U-8 fights alone, so its scenes stop
// nothing else. While the boss plays one (boss_holds.h kBossScenes) or a player is in one of its own events, and
// kBossSceneAfter after, the mod's other enemies of the fight (its crew, an escort, a hunter) are held still (HoldStill) and
// their hits on players taken away (NightmareSceneShields). Never the boss, its second, or the game's own units (U-8's young).
// So too while U-8 is out of the player's reach, up on the ceiling or down the shaft (U8Away), and while a player is on the
// floor from its hit (KnockedDownByBoss); and none of its others comes meanwhile (HoldNightmareAdds). The user, 2026-12-20:
// "Lickers keep spawning and they still don't stay still when something else happens, like when the U-8 goes to the ceiling and
// you can't do much" (their fight of 18:08: a tongue took 890 of 1000 health under its first trip up, three more Lickers came
// during two later ones).
void DriveNightmareScenes(NightmareFight& f, const rm::RunController::NightmareView& view, double now) {
    const double dt = f.sceneTickAt < 0.0 || GamePaused() ? 0.0 : std::clamp(now - f.sceneTickAt, 0.0, 0.25);
    f.sceneTickAt = now;
    for (double& since : f.sinceBossHit) since += dt;
    std::string key, what;  // the scene (BossSceneHold::scene) and the log's words for it
    double longest = kBossSceneLongest;
    std::string cls, action;
    if (f.boss != 0 && !f.bossFell && g->boss.unit == f.boss) {
        cls = engine::ClassName(f.boss);
        action = engine::CurrentActionName(f.boss);
        if (BossSceneAction(cls, action)) key = what = action;
        for (int slot = 0; slot < 4 && key.empty(); ++slot) {
            const auto p = engine::HumanPlayerInSlot(slot);
            const auto hp = p ? engine::ReadHp(p) : std::nullopt;
            // A fallen player is no scene (a co-op fall held in U-8's kill while the other fights on).
            if (!hp || hp->hp <= 0 || (ReadOr<std::uint32_t>(p + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) != 0) continue;
            const std::string pa = engine::CurrentActionName(p);
            if (!PlayerInBossEvent(cls, pa)) continue;
            key = "player " + std::to_string(slot + 1) + " in " + pa;
            what = key + ", the boss in " + action;
        }
        // U-8 out of reach: one scene for the whole trip, whatever it does on it.
        const int level = cls == "uEm43" ? ReadOr<std::int32_t>(f.boss + re5::off::kU8Level, kU8Platform) : kU8Platform;
        const char* away = cls == "uEm43" ? U8Away(level, action, engine::CurrentActionId(f.boss)) : nullptr;
        if (key.empty() && away != nullptr) {
            key = "out of reach";
            what = std::string("the boss ") + away;
            longest = kBossAwayLongest;
        }
        for (int slot = 0; slot < 4 && key.empty(); ++slot) {
            const auto p = engine::HumanPlayerInSlot(slot);
            const std::string pa = p ? engine::CurrentActionName(p) : std::string();
            if (!KnockedDownByBoss(cls, pa, f.sinceBossHit[static_cast<std::size_t>(slot)])) continue;
            key = "player " + std::to_string(slot + 1) + " down";
            what = key + " from the boss's hit";
        }
    }
    // The game's event camera on with no scene known here: logged (what the boss and the player were doing), so a scene this
    // list lacks shows in the next playtest (the Lickers' own grabs use it too).
    if (key.empty() && !cls.empty() && f.cameraSeen.size() < 8) {
        const auto cam = areacams::LastCamera();
        const auto local = engine::LocalPlayer();
        if (cam && local && ReadOr<std::uintptr_t>(cam + re5::off::kCamCtrlCurrent, 0) == cam + 0x2DE0) {
            const std::string pa = engine::CurrentActionName(local);
            if (f.cameraSeen.insert(action + "|" + pa).second) {
                RM_LOGI("nightmare: the event camera is on with %s in %s and %s in %s: no scene of its known here (the others go on)",
                        cls.c_str(), action.c_str(), engine::ClassName(local).c_str(), pa.c_str());
            }
        }
    }
    const bool held = BossSceneHolds(f.scene, key, dt, longest);
    g->run->HoldNightmareAdds(held);
    constexpr int kSceneLines = 40;
    if (!held) {
        if (f.sceneFrom >= 0.0) {
            if (f.scenesLogged <= kSceneLines) {
                RM_LOGI("nightmare: %s's scene over after %.1f s (%s): %zu enemies go on and more may come; %d of their hits taken away, %d "
                        "tries at a grab, %d attacks ended",
                        view.name.c_str(), now - f.sceneFrom, f.sceneWhat.c_str(), f.sceneHeld.size(), f.sceneHits, f.sceneFreed, f.sceneStopped);
            }
            f.sceneFrom = -1.0;
        }
        f.sceneHeld.clear();
        return;
    }
    const bool begins = f.sceneFrom < 0.0;
    if (begins) {
        f.sceneFrom = now;
        f.sceneWhat = what.empty() ? "its end" : what;
        f.sceneHits = f.sceneFreed = f.sceneStopped = 0;
    }
    // One that fell or went is held no more.
    std::erase_if(f.sceneHeld, [](const auto& h) {
        const auto hp = g->directorUnits.count(h.first) != 0 ? engine::ReadHp(h.first) : std::nullopt;
        return !hp || hp->hp <= 0;
    });
    std::map<std::uintptr_t, std::uintptr_t> grabbed;  // the grabber -> the player it has
    for (int slot = 0; slot < 4; ++slot) {
        const auto p = engine::HumanPlayerInSlot(slot);
        if (const auto by = EventGrabber(p)) grabbed[by] = p;
    }
    const std::size_t before = f.sceneHeld.size();
    for (const auto& [unit, id] : g->directorUnits) {
        if (unit == f.boss || unit == f.second || unit == g->boss.unit) continue;
        const auto hp = engine::ReadHp(unit);
        if (!hp || hp->hp <= 0) continue;
        const auto has = grabbed.find(unit);
        HoldInScene(f, unit, has != grabbed.end() ? has->second : 0, now, dt);
    }
    if (begins && f.scenesLogged++ < kSceneLines) {
        RM_LOGI("nightmare: %s's scene (%s): %zu enemies held still, their hits on players taken away, no more come", view.name.c_str(),
                f.sceneWhat.c_str(), f.sceneHeld.size());
    } else if (!begins && !what.empty() && what != f.sceneWhat && f.scenesLogged++ < kSceneLines) {
        f.sceneWhat = what;
        RM_LOGI("nightmare: %s's scene goes on (%s): %zu enemies held", view.name.c_str(), what.c_str(), f.sceneHeld.size());
    } else if (!begins && f.sceneHeld.size() > before && f.scenesLogged <= kSceneLines) {
        RM_LOGI("nightmare: one more enemy held in %s's scene (%zu now)", view.name.c_str(), f.sceneHeld.size());
    }
}

// A hit on a player by an enemy the Nightmare's scene holds: taken away (IncomingImpl, before the run counts it). Its tongue's
// and its weapon's too, and a grab's damage (it names no one) while it has the player.
bool NightmareSceneShields(std::uintptr_t attacker, std::uintptr_t player, int damage) {
    if (NightmareNowOffline() == nullptr) return false;
    NightmareFight& f = NightmareFightNow();
    if (f.sceneFrom < 0.0) return false;
    std::uintptr_t by = 0;
    if (attacker == 0) {
        const std::uintptr_t grabber = EventGrabber(player);
        if (f.sceneHeld.count(grabber) != 0) by = grabber;
    } else {
        for (const auto& [unit, h] : f.sceneHeld) {
            const bool tongue = engine::ClassName(unit) == "uEm32" && ReadOr<std::uintptr_t>(unit + re5::off::kLickerTongue, 0) == attacker;
            if (tongue || HitComesFrom(attacker, unit)) by = unit;
        }
    }
    if (by == 0) return false;
    if (f.sceneHits++ < 6) {
        RM_LOGI("nightmare: a hit of %d by %s %08X (%s) on a player in the scene taken away", damage, engine::ClassName(by).c_str(),
                static_cast<unsigned>(by), attacker == by ? "its own" : attacker == 0 ? "its grab" : engine::ClassName(attacker).c_str());
    }
    return true;
}

// ---- Jill's clone as Jill's partner (jill_pair.h; the Nightmare Jill workshop, 2026-12-18) ----

jillpair::Flat FlatOf(std::uintptr_t unit) {
    float at[3] = {};
    UnitPosition(unit, at);
    return {at[0], at[2]};
}

float HeightOf(std::uintptr_t unit) { return ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f); }

// Standing: not down (a downed player bleeds out at health 1, re5::off::kPlayerDownAtHp) nor dead.
bool PlayerStanding(std::uintptr_t p) {
    const auto hp = p ? engine::ReadHp(p) : std::nullopt;
    return hp && hp->hp > 1 && (ReadOr<std::uint32_t>(p + re5::off::kPlayerActionFlags, 0) & re5::off::kPlayerDeathMark) == 0;
}

// The human player behind a hit: the player, or the one whose grenade, shell or gun it was (a weapon's owner chain).
std::uintptr_t PlayerBehind(std::uintptr_t by) {
    for (int depth = 0; depth < 3 && by != 0; ++depth) {
        if (engine::HumanPlayerSlot(by) >= 0) return by;
        if (engine::ClassName(by).rfind("uWp", 0) != 0) return 0;
        by = ReadOr<std::uintptr_t>(by + re5::off::kWeaponOwner, 0);
    }
    return 0;
}

// A hit on the clone (Outgoing, under the mod's lock): an explosion (anything but a player's gun or knife, the computer
// partner's too, or a launcher's shell) lets her reel and breaks an armoured attack of hers; a gun's hit is shrugged off
// (hooks SetCloneRules).
void CloneHitTaken(const OutgoingHit& hit) {
    JillClone& c = g_jillClone;
    bool launcher = false;
    if (hit.attackerIsLocal && !engine::InMeleeAction(hit.attacker)) {
        SeatTurn turn(SeatTurn::OfUnit(hit.attacker));
        const auto base = EquippedWeaponBaseId();
        const rm::WeaponBaseDef* w = base ? g->content->FindWeapon(*base) : nullptr;
        launcher = w != nullptr && w->category == rm::WeaponCategory::Launcher;
    }
    c.hitAt = Now();
    c.hitExplosive = !hit.attackerIsPlayer || launcher;
    if (!c.hitExplosive) return;
    AllowCloneHurt(500);
    if (c.armoured) {
        c.armoured = false;
        SetCloneArmor(false);
    }
}

// The player the boss Jill fights (DriveJill): in Nightmare Jill's split screen the one she took, else the nearest standing.
std::uintptr_t JillFightsPlayer(std::uintptr_t jill, float& distance) {
    const JillClone& c = g_jillClone;
    if (c.unit != 0 && c.split.jill >= 0 && c.split.jill != c.split.clone && NightmareSecondUnit() == c.unit) {
        const std::uintptr_t p = engine::HumanPlayerInSlot(c.split.jill);
        if (PlayerStanding(p)) {
            distance = static_cast<float>(jillpair::Distance(FlatOf(jill), FlatOf(p)));
            return p;
        }
    }
    return NearestStanding(jill, distance);
}

void ReleaseJillClone() {
    JillClone& c = g_jillClone;
    if (c.unit == 0 && c.generation < 0) return;
    SetCloneRules(0, false, false);
    SetCloneArmor(false);
    SetJillPair(0, 0);
    TakeCloneRefusals();
    const int dropped = TakePairHitsDropped();
    if (c.unit != 0) {
        RM_LOGI("jill clone: let go (%d attacks, %d armoured; %d reels shrugged off, %d of them into rolls; %d hits between the Jills dropped)",
                c.attacks, c.armouredAttacks, c.shrugs, c.shrugRolls, dropped);
    }
    c = {};
}

// Her roll (cEm83ActAvoid): its +0x10 says which way (re5::off::kEm83AvoidWay), written before it starts as her brain does.
bool CloneRoll(std::uintptr_t clone, jillpair::RollWay way) {
    const auto ids = engine::ActionIdsOf(clone, "cEm83ActAvoid");
    if (ids.empty()) return false;
    const auto data = ReadOr<std::uintptr_t>(clone + re5::off::kCharActionData, 0);
    const auto action = data ? ReadOr<std::uintptr_t>(data + static_cast<std::size_t>(ids.front()) * 4, 0) : 0;
    if (!action || !SafeStore<std::int32_t>(action + re5::off::kEm83AvoidWay, static_cast<std::int32_t>(way))) return false;
    return engine::StartAction(clone, ids.front(), "cEm83ActAvoid", false);
}

// Face a player at once and keep her body turned to them (her moves turn her to re5::off::kEm83Heading).
void CloneFace(std::uintptr_t clone, std::uintptr_t player) {
    if (!clone || !player) return;
    const float yaw = static_cast<float>(jillpair::YawToward(FlatOf(clone), FlatOf(player)));
    engine::TurnTo(clone, yaw, 0);
    SafeStore<float>(clone + re5::off::kEm83Heading, yaw);
}

// A move's log line: the frequent ones (bursts, rolls, kicks, runs) capped at 60 a fight, the rest (team moves, armour,
// reels, targets) at 150, so a long fight still shows its team moves.
void CloneLine(JillClone& c, bool often, const char* fmt, ...) {
    int& count = often ? c.oftenLines : c.lines;
    if (count >= (often ? 60 : 150)) return;
    ++count;
    char text[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    RM_LOGI("jill clone: %s", text);
}

// A burst at `player`: from Ready at once, else her guns raised first (ReadyBgn; Fire once she is in Ready).
bool CloneFire(JillClone& c, std::uintptr_t clone, const std::string& action, std::uintptr_t player, const char* why, double now) {
    const bool often = std::strcmp(why, "the gunner") == 0;
    CloneFace(clone, player);
    if (action == "cEm83ActReady") {
        const bool ok = StartActionSpec(clone, "cEm83ActFire");
        CloneLine(c, often, "a burst (%s, from Ready): %s", why, ok ? "started" : "refused");
        c.fireQueued = false;
        return ok;
    }
    const bool ok = StartActionSpec(clone, "cEm83ActReadyBgn");
    c.fireQueued = ok;
    c.fireQueuedAt = now;
    c.fireWhy = why;
    CloneLine(c, often, "a burst (%s, in %s): her guns up %s", why, action.c_str(), ok ? "started" : "refused");
    return ok;
}

bool CloneRun(JillClone& c, std::uintptr_t clone, std::uintptr_t player, int why, double seconds, const jillpair::Flat& to, double now) {
    engine::TurnTo(clone, static_cast<float>(jillpair::YawToward(FlatOf(clone), to)), 0);
    const bool ok = StartActionSpec(clone, "cEm83ActRun");
    c.running = ok;
    c.runWhy = why;
    c.runFrom = now;
    c.runUntil = now + seconds;
    c.runAt = player;
    if (!ok) c.nextRunTry = now + 1.0;
    static const char* const kWhy[] = {"closing in", "rushing who hurt Jill", "the pincer"};
    CloneLine(c, why == 0, "a run (%s) to %.0f %.0f, %.1f m off: %s", kWhy[why], to.x, to.z, jillpair::Distance(FlatOf(clone), to) / 100.0,
              ok ? "started" : "refused");
    return ok;
}

void DriveJillClone(NightmareFight& f, const rm::RunController::NightmareView& view, double now) {
    using namespace jillpair;
    const auto* own = view.own;
    const std::uintptr_t clone = !f.secondFell ? f.second : 0;
    const auto cloneHp = clone ? engine::ReadHp(clone) : std::nullopt;
    if (own == nullptr || own->second_class != "uEm83" || own->second_tuning.empty() || !clone || !cloneHp || cloneHp->hp <= 0) {
        ReleaseJillClone();
        return;
    }
    JillClone& c = g_jillClone;
    const auto tune = [own](const char* key, double fallback) { return own->SecondTuning(key, fallback); };
    if (c.unit != clone || c.generation != g->matchGeneration) {
        ReleaseJillClone();
        c.unit = clone;
        c.generation = g->matchGeneration;
        c.nextCover = c.nextGuard = now;
        c.nextPincer = now + tune("pincer_every", 0.0);
        c.nextSummary = now + 20.0;
        RM_LOGI("jill clone: %08X driven (%zu settings: gunner %.0f, flinch only to explosions %.0f, armour 1 in %.0f, team moves cover %.0f s, "
                "finisher %.0f cm, guard %.0f s, crossfire %.0f s, split %.0f, pincer %.0f s)",
                static_cast<unsigned>(clone), own->second_tuning.size(), tune("gunner", 0.0), tune("flinch_only_explosives", 0.0),
                tune("armor_every", 0.0), tune("cover_every", 0.0), tune("finisher_range", 0.0), tune("guard_every", 0.0),
                tune("crossfire_every", 0.0), tune("split_players", 0.0), tune("pincer_every", 0.0));
    }
    SetCloneRules(clone, tune("flinch_only_explosives", 0.0) > 0.0, tune("no_rescue", 0.0) > 0.0);
    const std::uintptr_t jill = !f.bossFell && f.boss != 0 && g->boss.unit == f.boss ? f.boss : 0;
    SetJillPair(jill, jill ? clone : 0);
    const std::string action = engine::CurrentActionName(clone);
    const std::string jillAction = jill ? engine::CurrentActionName(jill) : std::string();

    // Who each fights: one Jill each in split screen while both players stand (split_players), both on the one left.
    const std::uintptr_t p0 = engine::HumanPlayerInSlot(0), p1 = engine::HumanPlayerInSlot(1);
    const bool s0 = PlayerStanding(p0), s1 = p1 != 0 && p1 != p0 && PlayerStanding(p1);
    const Flat jillAt = jill ? FlatOf(jill) : FlatOf(clone);
    const Split before = c.split;
    AssignSplit(c.split, s0, s1 && tune("split_players", 0.0) > 0.0, s0 ? Distance(jillAt, FlatOf(p0)) : 1e30,
                s1 ? Distance(jillAt, FlatOf(p1)) : 1e30);
    if (!s0 && s1 && c.split.clone < 0) c.split.jill = c.split.clone = 1;  // player 2 alone (split off)
    if (c.split.jill != before.jill || c.split.clone != before.clone) {
        CloneLine(c, false, "who fights whom: Jill player %d, the clone player %d", c.split.jill + 1, c.split.clone + 1);
    }
    std::uintptr_t target = c.split.clone >= 0 ? engine::HumanPlayerInSlot(c.split.clone) : 0;
    if (c.focusOn != 0 && now < c.focusUntil && PlayerStanding(c.focusOn)) target = c.focusOn;  // she covers Jill
    else c.focusOn = 0;
    c.target = target;
    // Her target and, split, Jill's: the game's (uEnemy +0x1BA4: her look and aim follow it).
    if (target != 0 && ReadOr<std::uintptr_t>(clone + re5::off::kEnemyTarget, 0) != target) {
        SafeStore<std::uintptr_t>(clone + re5::off::kEnemyTarget, target);
        if (c.targetWritten != target) CloneLine(c, false, "her target: player %d", engine::HumanPlayerSlot(target) + 1);
        c.targetWritten = target;
    }
    if (jill && c.split.jill >= 0 && c.split.jill != c.split.clone) {
        const std::uintptr_t jt = engine::HumanPlayerInSlot(c.split.jill);
        if (jt && ReadOr<std::uintptr_t>(jill + re5::off::kEnemyTarget, 0) != jt) {
            SafeStore<std::uintptr_t>(jill + re5::off::kEnemyTarget, jt);
            if (c.jillTargetWritten != jt) CloneLine(c, false, "Jill's target: player %d", c.split.jill + 1);
            c.jillTargetWritten = jt;
        }
    }
    const Flat at = FlatOf(clone);
    const double distance = target ? Distance(at, FlatOf(target)) : 1e30;
    const float dy = target ? HeightOf(clone) - HeightOf(target) : 0.0f;
    const bool sameFloor = std::fabs(dy) < 150.0f;
    const bool free = Free(action);
    const bool changed = action != c.last;
    // One move a tick: her action changes only at her next update, so what this tick started is not yet `action`; a later
    // rule must not start another over it.
    bool moved = false;

    // Jill's flinch rule (flinch "jill"). One in armor_every of her attacks cannot be broken at all.
    if (changed) {
        if (Attack(action) && !Attack(c.last)) {
            ++c.attacks;
            const double roll = static_cast<double>((c.picks * 2654435761u + 977u) % 1000u) / 1000.0;
            ++c.picks;
            c.armoured = bossarmor::Armoured(roll, tune("armor_every", 0.0));
            SetCloneArmor(c.armoured);
            if (c.armoured) {
                ++c.armouredAttacks;
                CloneLine(c, false, "her %s cannot be broken (%d of her %d attacks so far)", action.c_str(), c.armouredAttacks, c.attacks);
            }
        } else if (!Attack(action) && c.armoured) {
            c.armoured = false;
            SetCloneArmor(false);
        }
    }
    const CloneRefusals refused = TakeCloneRefusals();
    c.shrugs += refused.shrugged;
    c.armourRefusals += refused.armoured;
    c.grabRefusals += refused.grabs;
    const bool explosionNow = now - c.hitAt < 0.5 && c.hitExplosive;
    if ((refused.shrugged > 0 || refused.armoured > 0) && explosionNow && now - c.forcedAt > 1.0) {
        // An explosion's reel asked for before its hit's damage was known (refused as a gun's, or in an armoured attack the
        // explosion then broke): the reel all the same.
        AllowCloneHurt(300);
        const bool ok = StartActionSpec(clone, "cEm83ActDmgBlowS");
        c.forcedAt = now;
        if (ok) {
            moved = true;
            c.running = c.fireQueued = false;
        }
        CloneLine(c, false, "an explosion's reel (asked before its damage): %s", ok ? "played" : "refused");
    } else if (refused.shrugged > 0 && !explosionNow && now - c.lastShrugRoll >= tune("roll_every", 2.5) && !c.armoured &&
               !ContainsAny(action, {"Die", "Caught", "Pinion", "JumpDown", "Appear", "Dmg"})) {
        // Bullets never make her reel: a roll aside, or a roll then a burst, in turn.
        c.lastShrugRoll = now;
        const bool thenFire = (c.picks++ % 2) == 1;
        const bool ok = CloneRoll(clone, Aside(c.picks));
        if (ok) {
            ++c.shrugRolls;
            moved = true;
            c.gunner.fireAfterRoll = c.gunner.fireAfterRoll || thenFire;
            c.running = false;
            c.fireQueued = false;
        }
        CloneLine(c, true, "shrugs off a gun's reel in %s: a roll aside%s %s", action.c_str(), thenFire ? " and a burst" : "", ok ? "" : "REFUSED");
    }
    // A big burst in one action makes her reel (as Jill: kBossFlinchShare of her health, at most every kBossFlinchCooldown).
    {
        const int id = engine::CurrentActionId(clone);
        if (id != c.flinchAction || cloneHp->hp > c.hpAtStart) {
            c.flinchAction = id;
            c.hpAtStart = cloneHp->hp;
        } else if (!moved && c.hpAtStart - cloneHp->hp >= kBossFlinchShare * cloneHp->max && now >= c.flinchCooldownUntil && !c.armoured &&
                   !HurtReaction(action) && !DyingAction(action) && !ContainsAny(action, {"Caught", "Pinion", "JumpDown", "Appear"})) {
            const int taken = c.hpAtStart - cloneHp->hp;
            AllowCloneHurt(300);
            const bool ok = StartActionSpec(clone, "cEm83ActDmgNormalU");
            c.flinchCooldownUntil = now + kBossFlinchCooldown;
            c.forcedAt = now;
            c.flinchAction = engine::CurrentActionId(clone);
            c.hpAtStart = cloneHp->hp;
            c.running = c.fireQueued = false;
            moved = moved || ok;
            CloneLine(c, false, "a big burst (%d, %.1f%% of %d) in %s: her reel %s", taken, 100.0 * taken / cloneHp->max, cloneHp->max, action.c_str(),
                      ok ? "played" : "refused");
        }
    }
    // Up on a ledge with her player below: down she jumps (as Jill).
    if (target && dy > 200.0f && free) {
        if (c.upSince < 0.0) c.upSince = now;
        if (!moved && now - c.upSince > 1.0 && now >= c.nextJumpDown) {
            const bool ok = StartActionSpec(clone, "cEm83ActJumpDown");
            c.nextJumpDown = now + 2.0;
            if (ok) {
                moved = true;
                c.running = c.fireQueued = false;
            }
            CloneLine(c, false, "%.1f m above her player: jump down %s", dy / 100.0f, ok ? "started" : "refused");
        }
    } else if (dy <= 200.0f) {
        c.upSince = -1.0;
    }
    // A roll aside when a player holds their aim on her (dodge_chance, dodge_aim_seconds).
    if (const double dodge = tune("dodge_chance", 0.0); dodge > 0.0) {
        bool aimed = false;
        for (int seat = 0; seat < 2 && !aimed; ++seat) {
            const auto p = engine::HumanPlayerInSlot(seat);
            if (!p || engine::CurrentActionName(p).find("weapon_ready") == std::string::npos) continue;
            float fx = 0.0f, fz = 0.0f;
            if (!PlayerFacing(p, fx, fz)) continue;
            const Flat pa = FlatOf(p);
            const double dx = at.x - pa.x, dz = at.z - pa.z, len = std::hypot(dx, dz);
            aimed = len > 1.0 && (dx * fx + dz * fz) / len > 0.94;  // within about 20 degrees
        }
        if (!aimed) {
            c.aimSince = -1.0;
            c.aimHandled = false;
        } else {
            if (c.aimSince < 0.0) c.aimSince = now;
            if (!c.aimHandled && now - c.aimSince >= tune("dodge_aim_seconds", 1.5)) {
                c.aimHandled = true;
                const double roll = static_cast<double>((c.picks * 2654435761u) % 1000u) / 1000.0;
                ++c.picks;
                if (!moved && roll < dodge && (free || action == "cEm83ActFire")) {
                    const bool ok = CloneRoll(clone, Aside(c.picks));
                    if (ok) {
                        moved = true;
                        c.running = c.fireQueued = false;
                    }
                    CloneLine(c, true, "rolls aside from an aim: %s", ok ? "started" : "refused");
                }
            }
        }
    }

    // A burst asked for: Fire once her guns are up (Ready), or after 1.5 s whatever she is in; dropped if something else
    // took her (a reel, a roll).
    if (c.fireQueued && !moved && now - c.fireQueuedAt > 0.05) {
        const bool often = std::strcmp(c.fireWhy, "the gunner") == 0;
        if (action == "cEm83ActReady") {
            CloneFace(clone, target);
            const bool ok = StartActionSpec(clone, "cEm83ActFire");
            c.fireQueued = false;
            moved = moved || ok;
            CloneLine(c, often, "a burst (%s): %s", c.fireWhy, ok ? "fires" : "refused");
        } else if (action != "cEm83ActReadyBgn" || now - c.fireQueuedAt > 1.5) {
            const bool ok = action == "cEm83ActReadyBgn" && StartActionSpec(clone, "cEm83ActFire");
            c.fireQueued = false;
            moved = moved || ok;
            CloneLine(c, often, "a burst (%s): %s (in %s)", c.fireWhy, ok ? "fires late" : "dropped", action.c_str());
        }
    }
    // While she aims and fires her body keeps turning to her player.
    if (target && (action == "cEm83ActReadyBgn" || action == "cEm83ActReady" || action == "cEm83ActFire")) {
        SafeStore<float>(clone + re5::off::kEm83Heading, static_cast<float>(YawToward(at, FlatOf(target))));
    }
    if (action == "cEm83ActFire") c.gunner.lastFire = now;  // the pause runs from the burst's end

    // A run under way: steered to its point each tick; over once there, after its time, or once something else took her.
    if (c.running && !moved) {
        const std::uintptr_t around = c.runAt;
        const bool pincer = c.runWhy == 2;
        Flat to = around ? FlatOf(around) : at;
        if (pincer && jill && around) to = FlankPoint(FlatOf(around), FlatOf(jill), at, tune("pincer_distance", 700.0), 0.6);
        const double left = Distance(at, to);
        const double arrive = pincer ? 150.0 : c.runWhy == 1 ? tune("range_near", 600.0) : 0.5 * (tune("range_near", 600.0) + tune("range_far", 1200.0));
        if (action != "cEm83ActRun" && now - c.runFrom > 0.3) {
            c.running = false;
            CloneLine(c, c.runWhy == 0, "her run ended by %s after %.1f s", action.c_str(), now - c.runFrom);
        } else if (left <= arrive || now >= c.runUntil || !around || !PlayerStanding(around)) {
            c.running = false;
            CloneLine(c, c.runWhy == 0, "her run %s after %.1f s, %.1f m from its point", left <= arrive ? "arrived" : "gave up", now - c.runFrom,
                      left / 100.0);
            if (around && PlayerStanding(around)) {
                moved = CloneFire(c, clone, action, around, pincer ? "the pincer" : c.runWhy == 1 ? "covering Jill" : "closed in", now) || moved;
            }
        } else {
            const float yaw = static_cast<float>(YawToward(at, to));
            engine::TurnTo(clone, yaw, 4);
            SafeStore<float>(clone + re5::off::kEm83Heading, yaw);
        }
    }

    // The team moves (Jill standing).
    if (jill) {
        const bool jillChanged = jillAction != c.jillLast;
        float jd = 0.0f;
        const std::uintptr_t jillPlayer = JillFightsPlayer(jill, jd);
        // Cover fire: Jill goes in close, the clone opens fire on her player at once.
        if (!moved && jillChanged && JillCloseMove(jillAction) && jillPlayer && (free || action == "cEm83ActReadyBgn") && !c.running &&
            Due(c.nextCover, now, tune("cover_every", 0.0))) {
            c.focusOn = jillPlayer;  // her aim and target on Jill's player while she covers her
            c.focusUntil = now + 3.0;
            SafeStore<std::uintptr_t>(clone + re5::off::kEnemyTarget, jillPlayer);
            moved = CloneFire(c, clone, action, jillPlayer, "cover fire for Jill's close move", now);
        }
        // Set-up and finisher: the player the clone's kick put down is up again: Jill comes in, her slide from afar, her sweep
        // up close.
        if (c.finisher.seat >= 0) {
            const std::uintptr_t p = engine::HumanPlayerInSlot(c.finisher.seat);
            const FinisherStep step = StepFinisher(c.finisher, now, p != 0 && PlayerHurt(engine::CurrentActionName(p)));
            if (step == FinisherStep::Due && p && PlayerStanding(p) && tune("finisher_range", 0.0) > 0.0) {
                const double d = Distance(FlatOf(jill), FlatOf(p));
                const bool floor = std::fabs(HeightOf(jill) - HeightOf(p)) < 150.0f;
                if (JillFree(jillAction) && d <= tune("finisher_range", 0.0) && floor) {
                    engine::TurnTo(jill, static_cast<float>(YawToward(FlatOf(jill), FlatOf(p))), 0);
                    const char* move = d > 300.0 ? "cEm84ActAtckSliding" : "cEm84ActAtckAshibarai";
                    const bool ok = StartActionSpec(jill, move);
                    CloneLine(c, false, "the finisher: player %d up after the clone's kick, Jill's %s from %.1f m: %s", engine::HumanPlayerSlot(p) + 1,
                              move, d / 100.0, ok ? "started" : "refused");
                } else {
                    CloneLine(c, false, "the finisher skipped: Jill in %s, %.1f m off%s", jillAction.c_str(), d / 100.0, floor ? "" : ", another floor");
                }
            } else if (step == FinisherStep::Dropped) {
                CloneLine(c, false, "the clone's kick put no one down: no finisher");
            }
        }
        // She covers Jill: Jill reels (an explosion, a big burst), the clone rushes whoever did it, firing.
        if (jillChanged && JillReel(jillAction) &&
            ((now - g_bossLastHit.at < 0.5 && g_bossLastHit.explosive) || now - g_bossFlinch.forcedAt < 0.5)) {
            const std::uintptr_t hitter = now - g_bossLastHit.at < 0.5 ? PlayerBehind(g_bossLastHit.by) : 0;
            const std::uintptr_t by = hitter != 0 ? hitter : jillPlayer;
            if (by && PlayerStanding(by) && Due(c.nextGuard, now, tune("guard_every", 0.0))) {
                c.focusOn = by;
                c.focusUntil = now + 6.0;
                SafeStore<std::uintptr_t>(clone + re5::off::kEnemyTarget, by);
                const double d = Distance(at, FlatOf(by));
                CloneLine(c, false, "Jill reels (%s): the clone goes for player %d (%s), %.1f m off", jillAction.c_str(), engine::HumanPlayerSlot(by) + 1,
                          hitter ? "who hit her" : "Jill's player", d / 100.0);
                if (!moved && (free || action == "cEm83ActFire")) {
                    c.running = c.fireQueued = false;
                    if (d > tune("range_near", 600.0)) moved = CloneRun(c, clone, by, 1, 2.0, FlatOf(by), now);
                    else moved = CloneFire(c, clone, action, by, "covering Jill", now);
                }
            }
        }
        // Crossfire: both raise their guns (the notice warns), a beat, both fire.
        if (!target && c.cross.raising) {
            c.cross.raising = false;
            CloneLine(c, false, "CROSSFIRE called off: her player is down");
        }
        if (target) {
            const bool ready = !moved && free && !c.running && !c.fireQueued && JillFree(jillAction) && jillPlayer != 0;
            const CrossStep step = StepCrossfire(c.cross, now, tune("crossfire_every", 0.0), tune("crossfire_beat", 1.0), ready);
            if (step == CrossStep::Raise) {
                g->notice = "CROSSFIRE";
                g->noticeUntil = now + tune("crossfire_beat", 1.0) + 0.8;
                CloneFace(clone, target);
                engine::TurnTo(jill, static_cast<float>(YawToward(FlatOf(jill), FlatOf(jillPlayer))), 0);
                const bool a = StartActionSpec(clone, "cEm83ActReadyBgn");
                const bool b = StartActionSpec(jill, "cEm84ActReadyBgn");
                moved = moved || a;
                CloneLine(c, false, "CROSSFIRE: both raise their guns (the clone %s, Jill %s)", a ? "up" : "REFUSED", b ? "up" : "REFUSED");
            } else if (step == CrossStep::Shoot) {
                // Only who still holds the raise fires (a grenade's reel, a climb or a roll in the beat is left alone).
                const bool cloneHolds = !moved && (action == "cEm83ActReadyBgn" || action == "cEm83ActReady");
                const bool jillHolds = jillAction == "cEm84ActReadyBgn" || jillAction == "cEm84ActReady" || jillAction == "cEm84ActReadyTurn";
                bool a = false, b = false;
                if (cloneHolds) {
                    CloneFace(clone, target);
                    a = StartActionSpec(clone, "cEm83ActFire");
                    moved = moved || a;
                }
                if (jillHolds) {
                    engine::TurnTo(jill, static_cast<float>(YawToward(FlatOf(jill), FlatOf(jillPlayer))), 0);
                    b = StartActionSpec(jill, "cEm84ActFire");
                }
                c.gunner.lastFire = now;
                CloneLine(c, false, "CROSSFIRE: both fire (the clone %s in %s, Jill %s in %s)", a ? "fires" : cloneHolds ? "REFUSED" : "not ready",
                          action.c_str(), b ? "fires" : jillHolds ? "REFUSED" : "not ready", jillAction.c_str());
            }
        }
        // The pincer: Jill in front of the clone's player, the clone runs round to their back or side.
        if (!moved && target && free && !c.running && !c.fireQueued && !c.cross.raising && sameFloor && tune("pincer_every", 0.0) > 0.0 &&
            now >= c.nextPincer && Distance(FlatOf(jill), FlatOf(target)) < 900.0) {
            c.nextPincer = now + tune("pincer_every", 0.0);
            const Flat to = FlankPoint(FlatOf(target), FlatOf(jill), at, tune("pincer_distance", 700.0), 0.6);
            moved = CloneRun(c, clone, target, 2, tune("pincer_seconds", 4.0), to, now);
        }
        c.jillLast = jillAction;
    } else {
        c.jillLast.clear();
        c.cross.raising = false;
    }

    // The gunner: her own moves between the team's.
    if (tune("gunner", 0.0) > 0.0 && !moved && !c.running && !c.fireQueued && !c.cross.raising) {
        Gunner gt;
        gt.range_near = tune("range_near", gt.range_near);
        gt.range_far = tune("range_far", gt.range_far);
        gt.kick_range = tune("kick_range", gt.kick_range);
        gt.kick_every = tune("kick_every", gt.kick_every);
        gt.fire_every = tune("fire_every", gt.fire_every);
        gt.idle_max = tune("idle_max", gt.idle_max);
        gt.roll_every = tune("roll_every", gt.roll_every);
        const Move move = PickGunner(gt, c.gunner, now, free, target != 0, sameFloor, distance);
        switch (move) {
            case Move::Kick: {
                CloneFace(clone, target);
                const bool ok = StartActionSpec(clone, "cEm83ActAtckKick");
                if (!ok) c.gunner.rollAfterKick = false;
                CloneLine(c, true, "her kick at %.1f m (in %s): %s", distance / 100.0, action.c_str(), ok ? "started" : "refused");
                break;
            }
            case Move::RollBack: {
                CloneFace(clone, target);
                const bool ok = CloneRoll(clone, RollWay::Back);
                CloneLine(c, true, "rolls back from her player at %.1f m: %s", distance / 100.0, ok ? "started" : "refused");
                break;
            }
            case Move::Fire:
                CloneFire(c, clone, action, target, "the gunner", now);
                break;
            case Move::Run:
                if (action != "cEm83ActRun" && now >= c.nextRunTry) CloneRun(c, clone, target, 0, 2.5, FlatOf(target), now);
                break;
            case Move::None:
                break;
        }
    }
    if (now >= c.nextSummary) {
        c.nextSummary = now + 20.0;
        RM_LOGI("jill clone: in %s, player %.1f m off; %d attacks (%d armoured), reels shrugged %d (rolls %d), refused in armour %d, grabs "
                "refused %d, hits between the Jills dropped %d",
                action.c_str(), distance < 1e29 ? distance / 100.0 : -1.0, c.attacks, c.armouredAttacks, c.shrugs, c.shrugRolls, c.armourRefusals,
                c.grabRefusals, TakePairHitsDropped());
    }
    c.last = action;
}

void DriveNightmareFight(double now) {
    const auto* view = NightmareNowOffline();
    if (view == nullptr || !g->match.inMatch) {
        g->run->HoldNightmareAdds(false);
        ReleaseJillClone();
        return;
    }
    NightmareFight& f = NightmareFightNow();
    DriveNightmareScenes(f, *view, now);
    DriveJillClone(f, *view, now);
    // The second boss's fall (the director's: it counts dead at 1 health, then dives or falls: TameAddDeaths).
    if (f.second != 0 && !f.secondFell && g->run->NightmareSecond() == rm::Director::SecondBoss::Fallen) {
        f.secondFell = true;
        f.secondFellAt = now;
        NightmareOneLeft(f.bossFell ? 0 : f.boss, view->name, f.secondName, now);
    }
    // Its second boss can't come (its class not loaded with the stage, no point for it): the boss alone, faster, so the
    // Nightmare is still harder than its simple fight.
    if (!f.secondGone && f.boss != 0 && !f.bossFell && view->own != nullptr && !view->own->second_class.empty() &&
        g->run->NightmareSecond() == rm::Director::SecondBoss::Gone) {
        f.secondGone = true;
        const double speed = g->content->economy().nightmare.swift_speed;
        if (const auto it = g_traits.find(f.boss); it != g_traits.end() && speed > 1.0) it->second.speed *= speed;
        g->toasts.Push(Plain(view->own->second_name) + " never came: " + Plain(view->name) + " is faster instead");
        RM_LOGW("nightmare: its second boss %s never came (not loaded or no point): %s x%.2f faster instead",
                view->own->second_class.c_str(), view->name.c_str(), speed);
    }
    if (f.boss != 0 && !f.bossFell && g->boss.dead) {
        f.bossFell = true;
        if (f.second != 0 && !f.secondFell) NightmareOneLeft(f.second, f.secondName, view->name, now);
    }
    // Its crew's deaths: the ammo they drop (Aheri's deck: "drop ammo").
    const double ammo = view->own != nullptr ? view->own->crew_ammo : 0.0;
    for (auto it = f.crew.begin(); it != f.crew.end();) {
        const std::uintptr_t unit = *it;
        const auto hp = g->directorUnits.count(unit) != 0 ? engine::ReadHp(unit) : std::nullopt;
        if (hp && hp->hp > 0) {
            ++it;
            continue;
        }
        ++f.crewDeaths;
        if (ammo > 0.0) {
            SeatTurn turn(NearestSeat(unit));
            GiveAheriAmmo(ammo, "a Nightmare crew's death");
        }
        it = f.crew.erase(it);
    }
}
