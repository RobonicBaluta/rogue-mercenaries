// ---- Midnight Wesker's own dodge (the Wesker and Uroboros Wesker workshop, desk wesker-and-uroboros-wesker, 2026-12-28) --------
// The user: "when it upgrades and "evades" an attack I want the actual evasion that the boss uses". Their picks on the page: the
// build dodges by itself (rm::SkinBuild::dodge_seconds, Midnight's 6): the next blow, shot or grab misses (IncomingImpl,
// WeskerDodges, before the run counts it: nothing taken, no reaction, no cheat death spent; blasts are not dodged), and next tick
// he sidesteps it with the boss's own dodge, by where it came from (in front kDodgeRight or kDodgeLeft, from behind
// kDodgeRightBack or kDodgeLeftBack, away from its side), ridden kDodgeRide aside (shorter before a wall; the other side when
// that one is shut), untouchable and unstoppable while it plays (RunController::GuardUntil); a grab is broken as it begins
// (BreakGrab) and the sidestep follows once he is out of it. Ready again dodge_seconds after: a pip on his health ring shows it
// (own_hud_draw.inc). Every third dodge answers whoever missed with the boss's Successive Kick, flooring them (no button); with
// his burst at Lv 3 the burst goes off after each dodge (and kick) if it is ready (its counter since the Skills Upgrade workshop:
// a dash away and the burst on any hit while it was ready); either only while he is free after it. None while he is
// transformed (the form takes no reaction), down, dying, climbing, in a hit's reaction, in a melee blow of his own, in a screen
// or in a move of his own (the second read, 2026-12-29). Each seat's own; online this PC's player's, the partner seeing the
// motions on the copy (wesker::Look) and the kick's hits the host's.
constexpr float kDodgeRide = 250.0f;        // 2.5 m aside
constexpr float kDodgeLeast = 100.0f;       // less room than this on its side: the other side
constexpr double kDodgeAskWindow = 0.6;     // a dodge asked for plays within this (the hits meanwhile do nothing either)
constexpr double kDodgeGrabWindow = 1.5;    // a grab's: its release (plaga_stick_out, about 0.85 s in 0.4.0e's test) first
constexpr double kDodgeGuard = 0.9;         // untouchable while it plays
constexpr double kDodgeLongest = 1.4;       // its motion's end waited for this long at most
constexpr int kDodgeKickEvery = 3;
constexpr float kKickAnswerReach = 600.0f;  // whoever missed, this near, is answered (else the nearest this near)
constexpr float kKickStop = 120.0f;         // the kick's carry brings him no nearer than this to the one it answers
constexpr float kKickTravel = 424.0f;       // the kick's own carry (0x2C's root, 4.2 m)
constexpr float kKickHitReach = 320.0f;     // its blows: everyone ahead this near (within kKickHitCos of his facing) ...
constexpr float kKickHitCos = 0.5f;
constexpr std::size_t kKickHitMost = 6;     // ... at most this many, the one it answers among them
constexpr int kKickDamage = 400;
constexpr double kKickGuard = 1.2;          // untouchable through its blows
constexpr double kKickLongest = 2.0;

struct WeskerDodge {
    int generation = -1;
    std::uintptr_t unit = 0;     // his player now (the HUD's pip)
    double seconds = 0.0;        // the build's dodge_seconds (0: this seat's build has none)
    double readyAt = 0.0;        // ready from then
    std::uintptr_t attacker = 0; // the hit or hold dodged: its maker
    double askedAt = -1.0;       // ... when (-1: none waiting)
    bool grab = false;
    std::uintptr_t grabTried = 0;  // the hold tried last (BreakGrab: one try a hold)
    int phase = 0;                 // 0 none, 1 the dodge plays, 2 the kick
    std::string move;              // the boss move playing for it ("" none)
    double phaseAt = 0.0;
    std::uintptr_t answer = 0;     // whom the kick answers
    bool kickOwed = false;         // the third dodge's kick, waiting for someone near
    float kickFrom[3] = {};        // the kick's line (StepKickLine): where it began, its way, how far it may carry him
    float kickDx = 0.0f, kickDz = 1.0f, kickReach = 0.0f;
    bool kickLanded = false;
    int dodges = 0, kicks = 0, held = 0;
};
std::array<WeskerDodge, 4> g_weskerDodges{};

// `seat`'s, a new match's fresh (ready, none counted).
WeskerDodge& DodgeOfSeat(int seat) {
    WeskerDodge& d = g_weskerDodges[static_cast<std::size_t>(std::clamp(seat, 0, 3))];
    if (d.generation != g->matchGeneration) {
        d = WeskerDodge{};
        d.generation = g->matchGeneration;
    }
    return d;
}

// The HUD's pip (own_hud_draw.inc): -1 none (no dodge on this player's build), else how ready it is, 0..1 (1: ready).
float DodgePipShare(std::uintptr_t unit, double now) {
    for (const WeskerDodge& d : g_weskerDodges) {
        if (!unit || d.generation != g->matchGeneration || d.unit != unit || d.seconds <= 0.0) continue;
        if (now >= d.readyAt) return 1.0f;
        return std::clamp(static_cast<float>(1.0 - (d.readyAt - now) / d.seconds), 0.0f, 0.999f);
    }
    return -1.0f;
}

// A hold the dodge can break here: a grab family's (kGrabFamilies), not a kill under way; on the host's or a solo PC also Uroboros
// Wesker's drill and an Uroboros' grab (BreakGrab: their own escapes). The guest's PC only the families (a boss's hold is the
// host's to end, DriveOnlineGrabs).
bool DodgeCanBreak(const std::string& hold, std::uintptr_t action) {
    if (hold.empty() || hold == "cEm20ActAtkExecKill_PL") return false;
    const std::string family = hold.substr(0, 5);
    for (const GrabFamily& f : kGrabFamilies) {
        if (family == f.family) return true;
    }
    if (g_specialsSide == SpecialsSide::OnlineGuest) return false;
    if (family == "cEm82") return true;
    const auto grabber = ReadOr<std::uintptr_t>(action + kHoldGrabber, 0);
    const std::string cls = grabber ? engine::ClassName(grabber) : std::string();
    return cls == "uEm40" || cls == "uEm41";
}

// The dodge may come now: he is free (SpecialBlocked "": on his feet and in control, no screen), not in a melee blow of his own
// (a neck snap or a throw would leave its enemy in its half of the pair), or held in a hold it can break and has not tried yet
// (and not down, dying or in a screen: SpecialBlocked names the hold itself). Never in a hit's reaction (it would lift him off
// the floor mid-fall) nor in Uroboros' form (its scene, worn, its end).
bool DodgeMayCome(std::uintptr_t player, const WeskerDodge& d) {
    if (g_uro.player != 0 && g_uro.player == player) return false;
    const std::string blocked = SpecialBlocked(player);
    if (blocked.empty()) return engine::CurrentActionName(player).rfind("cPlAction_pl_act_attack_", 0) != 0;
    std::uintptr_t action = 0;
    const std::string hold = PlayerHold(player, action);
    return !hold.empty() && hold == blocked && action != d.grabTried && DodgeCanBreak(hold, action);
}

// IncomingImpl, the hit player's turn, before the run counts the hit: whether it is dodged (nothing taken, no reaction, no cheat
// death spent; DriveWeskerDodge plays it next tick). A blast is never dodged (the user's pick: a blow, a shot or a grab), but
// while a dodge is coming every hit does nothing.
bool WeskerDodges(std::uintptr_t player, std::uintptr_t attacker, bool blast, double now) {
    if (!player || !attacker) return false;
    if (OnlineArenaOwnsMatch() ? player != engine::LocalPlayer() : engine::HumanPlayerSlot(player) < 0) return false;
    bool dodges = false, fresh = false;
    int seat = 0, count = 0;
    WithSpecialsRun([&] {
        rm::RunController& run = SpecialsRun();
        if (!run.HasActiveRun() || run.phase() != rm::Phase::ArenaActive) return;
        const double seconds = run.state().character.build.dodge_seconds;
        if (seconds <= 0.0) return;
        seat = run.ActiveSeat();
        WeskerDodge& d = DodgeOfSeat(seat);
        if (d.askedAt >= 0.0 && now - d.askedAt < (d.grab ? kDodgeGrabWindow : kDodgeAskWindow)) {
            dodges = true;  // the dodge coming: the hits till it plays do nothing either (a broken grab's: through its release)
            return;
        }
        // Already untouchable (a heal's seconds, his dodge or kick playing, a dash): the run takes nothing; the dodge stays ready.
        if (blast || run.Invulnerable(now)) return;
        if (now < d.readyAt || d.phase != 0 || MovePlaying() || g_busy.slot >= 0 || !DodgeMayCome(player, d)) return;
        d.attacker = attacker;
        d.askedAt = now;
        d.grab = false;
        d.seconds = seconds;
        d.readyAt = now + seconds;
        count = d.dodges + 1;
        run.GuardUntil(now + kDodgeAskWindow);
        dodges = fresh = true;
    });
    if (fresh) {
        static int told = 0;
        if (told++ < 40) RM_LOGI("wesker dodge: player %d: a hit by %s dodged (his dodge %d)", seat + 1, engine::ClassName(attacker).c_str(), count);
    }
    return dodges;
}

// The hold he is in: its grabber thrown off and his release started where it has one (BreakGrab: one try a hold, a boss's asked
// again till it holds him). True when it was made to let go; he is out of it a tick or two later. The guest's PC: on its own copy
// of the grabber, as DriveOnlineGrabs does when the host never saw the hold (the freed player is the one the host's copies).
bool DodgeBreaksGrab(std::uintptr_t local, WeskerDodge& d) {
    const bool guest = g_specialsSide == SpecialsSide::OnlineGuest;
    return BreakGrab(local, d.grabTried, guest ? 0 : OnlineArenaOwnsMatch() ? OnlineBossUnit() : g->boss.unit, true);
}

// He may follow a dodge up (its kick, his burst): free (SpecialBlocked "", or the borrowed motion's hold as it ends) and in no
// hold; else the kick waits for the next dodge and the burst is not fired.
bool DodgeFollowUpMay(std::uintptr_t local) {
    const std::string blocked = SpecialBlocked(local);
    std::uintptr_t hold = 0;
    return (blocked.empty() || blocked == kHoldClass) && PlayerHold(local, hold).empty();
}

// His sidestep away from d.attacker: the boss's motion by where it came from, his ride aside (StepSpecial's "dash" ride).
void StartWeskerDodge(double now, rm::RunController& run, std::uintptr_t local, WeskerDodge& d) {
    float at[3];
    UnitPosition(local, at);
    float fx = 0.0f, fz = 1.0f;
    PlayerFacing(local, fx, fz);
    const float rx = -fz, rz = fx;  // his right (the dodges' roots: x negative is his right, his own +z ahead)
    bool front = true, right = true;  // nobody to dodge from: to his right
    std::string from = "nobody";
    if (d.attacker) {
        float a[3];
        UnitPosition(d.attacker, a);
        const float ax = a[0] - at[0], az = a[2] - at[2];
        front = ax * fx + az * fz >= 0.0f;
        right = ax * rx + az * rz <= 0.0f;  // away from it: it on his left, to his right
        from = engine::ClassName(d.attacker) + (front ? " ahead" : " behind") + (right ? " on his left" : " on his right");
    }
    std::string why;
    float end[3];
    const float side = right ? 1.0f : -1.0f;
    float reach = ClearDistance(at, rx * side, rz * side, kDodgeRide, end, why);
    if (reach < kDodgeLeast) {
        std::string otherWhy;
        float other[3];
        const float otherReach = ClearDistance(at, -rx * side, -rz * side, kDodgeRide, other, otherWhy);
        if (otherReach > reach) {
            right = !right;
            reach = otherReach;
            for (int k = 0; k < 3; ++k) end[k] = other[k];
            why = "its side shut (" + why + "), the other: " + otherWhy;
        }
    }
    const char* move = front ? (right ? kDodgeRight : kDodgeLeft) : (right ? kDodgeRightBack : kDodgeLeftBack);
    EndSpecialMove("replaced: the dodge");
    g_move.kind = "dash";  // the dash's ride carries him aside (StepSpecial)
    g_move.move = "dodge";
    g_move.slot = -1;
    g_move.start = now;
    g_move.until = now + kDodgeRideSeconds;
    for (int k = 0; k < 3; ++k) {
        g_move.origin[k] = at[k];
        g_move.end[k] = end[k];
    }
    run.GuardUntil(now + kDodgeGuard, true);  // no damage, no reaction, a grab broken (RunController::BreaksGrabs)
    g_move.borrowed = StartBossMove(local, move, now);
    if (!g_move.borrowed) {
        StartDodgeAnimation(local, end);  // without the boss's motions (uEm80 not loaded): his own dodge
        WeskerSound(kWeskerDodgeSound);
    }
    ++d.dodges;
    if (d.dodges % kDodgeKickEvery == 0) d.kickOwed = true;
    d.phase = 1;
    d.move = g_move.borrowed ? move : "";
    d.phaseAt = now;
    d.answer = d.attacker;
    g->notice = d.grab ? "GRAB DODGED" : "DODGE";
    g->noticeUntil = now + 0.9;
    RM_LOGI("wesker dodge: player %d dodges %s %s: %s, %.1f m aside (%s); dodge %d%s, ready again in %.0f s", run.ActiveSeat() + 1,
            d.grab ? "a grab by" : "a hit by", from.c_str(), g_move.borrowed ? move : "his own dodge (no boss motion)", reach / 100.0f,
            why.c_str(), d.dodges, d.kickOwed ? " (the kick's turn)" : "", d.readyAt - now);
}

// The kick's carry (its root) held on its line: no further along it than kickReach (the one it answers, a wall), his sideways
// drift left to it.
void StepKickLine(std::uintptr_t local, WeskerDodge& d) {
    float p[3];
    UnitPosition(local, p);
    const float along = (p[0] - d.kickFrom[0]) * d.kickDx + (p[2] - d.kickFrom[2]) * d.kickDz;
    if (along <= d.kickReach) return;
    const float back = along - d.kickReach;
    const float to[3] = {p[0] - d.kickDx * back, p[1], p[2] - d.kickDz * back};
    engine::WarpUnit(local, to);
    ++d.held;
}

// Every third dodge (kickOwed): the boss's Successive Kick at whoever missed, near enough, else the nearest; none near, it waits
// for the next dodge. True when it began.
bool StartSuccessiveKick(double now, rm::RunController& run, std::uintptr_t local, WeskerDodge& d) {
    float at[3];
    UnitPosition(local, at);
    std::uintptr_t foe = 0;
    float foeAt[3] = {};
    float best = kKickAnswerReach;
    const auto floorDistance = [&](std::uintptr_t e, float p[3]) {
        const auto hp = engine::ReadHp(e);
        if (!hp || hp->hp <= 0 || engine::ClassName(e).rfind("uEm", 0) != 0) return -1.0f;
        UnitPosition(e, p);
        if (std::fabs(p[1] - at[1]) > kMaxStep) return -1.0f;
        return Horizontal(at, p);
    };
    std::string whom = "whoever missed";
    if (d.answer) {
        float p[3];
        if (const float dist = floorDistance(d.answer, p); dist >= 0.0f && dist <= kKickAnswerReach) {
            foe = d.answer;
            best = dist;
            for (int k = 0; k < 3; ++k) foeAt[k] = p[k];
        }
    }
    if (!foe) {
        whom = "the nearest";
        for (const auto& [enemy, dist] : EnemiesAround(local, kKickAnswerReach, -1.0f, 0.0f, 1.0f)) {
            (void)dist;
            float p[3];
            const float h = floorDistance(enemy, p);
            if (h < 0.0f || h > best) continue;
            foe = enemy;
            best = h;
            for (int k = 0; k < 3; ++k) foeAt[k] = p[k];
        }
    }
    if (!foe) {
        static int told = 0;
        if (told++ < 10) RM_LOGI("wesker dodge: the kick's turn, nobody within %.0f m to answer; it waits for the next dodge", kKickAnswerReach / 100.0f);
        return false;
    }
    FacePoint(local, foeAt);
    if (!StartBossMove(local, kSuccessiveKick, now)) return false;
    float dx = foeAt[0] - at[0], dz = foeAt[2] - at[2];
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len > 1.0f) {
        dx /= len;
        dz /= len;
    } else {
        dx = 0.0f;
        dz = 1.0f;
        PlayerFacing(local, dx, dz);
    }
    std::string why;
    float end[3];
    const float clear = ClearDistance(at, dx, dz, kKickTravel, end, why);
    for (int k = 0; k < 3; ++k) d.kickFrom[k] = at[k];
    d.kickDx = dx;
    d.kickDz = dz;
    d.kickReach = std::min(clear, std::max(0.0f, len - kKickStop));
    d.kickLanded = false;
    d.held = 0;
    d.kickOwed = false;
    d.phase = 2;
    d.move = kSuccessiveKick;
    d.phaseAt = now;
    d.answer = foe;
    ++d.kicks;
    run.GuardUntil(now + kKickGuard, true);
    g->notice = "SUCCESSIVE KICK";
    g->noticeUntil = now + 1.2;
    RM_LOGI("wesker dodge: the third dodge's answer: the Successive Kick at %s (%s, %.1f m), his carry held to %.1f m (%s); kick %d",
            engine::ClassName(foe).c_str(), whom.c_str(), len / 100.0f, d.kickReach / 100.0f, why.c_str(), d.kicks);
    return true;
}

// BossStepLands: the kick's blows, once: whom it answers and everyone ahead within kKickHitReach, floored (a boss only hit); an
// online guest's hits go to the host (as a dash's).
void SuccessiveKickLands(std::uintptr_t local, double now) {
    WeskerDodge& d = DodgeOfSeat(SpecialsRun().ActiveSeat());
    if (d.kickLanded) return;
    d.kickLanded = true;
    float at[3];
    UnitPosition(local, at);
    float fx = d.kickDx, fz = d.kickDz;
    PlayerFacing(local, fx, fz);
    const online_specials::Move before = std::exchange(g_specialsMove, online_specials::Move::Dash);
    std::vector<std::uintptr_t> struck;
    std::string results;
    for (const auto& [enemy, dist] : EnemiesAround(local, kKickHitReach, -1.0f, 0.0f, 1.0f)) {
        float e[3];
        UnitPosition(enemy, e);
        if (std::fabs(e[1] - at[1]) > kMaxStep) continue;
        const float dx = e[0] - at[0], dz = e[2] - at[2];
        if (enemy != d.answer && dist > 1.0f && (dx * fx + dz * fz) / dist < kKickHitCos) continue;
        const bool boss = IsArenaBoss(enemy);
        results += " " + StrikeEnemy(enemy, kKickDamage, boss ? -1 : re5::off::kEm10DmgFlyoff, now);
        struck.push_back(enemy);
        if (struck.size() >= kKickHitMost) break;
    }
    g_specialsMove = before;
    if (!struck.empty()) ImpactWeight(struck, false, now, "the successive kick");
    RM_LOGI("wesker dodge: the Successive Kick lands (%d each):%s", kKickDamage, results.empty() ? " nobody in reach" : results.c_str());
}

// After a dodge (and its kick): the burst at Lv 3, if it is ready (it spends it, as a press would).
void DodgeBurst(double now, rm::RunController& run, std::uintptr_t local, const char* after) {
    const int slot = run.MoveSlotOf("burst");
    if (slot < 0 || run.MoveLevel(slot) < 2 || !run.Special(now, slot).ready || MovePlaying() || g_busy.slot >= 0) return;
    const rm::SkinSpecial& sp = run.ActiveSpecial(now, slot);
    if (sp.kind != "burst") return;
    const online_specials::Move before = std::exchange(g_specialsMove, SpecialsMoveOf(sp.kind));
    StartBurst(now, sp, local, slot, after);
    g_specialsMove = before;
}

// DriveSpecial, each tick of an arena: a hold broken when the dodge is ready, a dodge asked for played, the dodge's end (the kick's
// turn, the burst), the kick's carry and end.
void DriveWeskerDodge(double now, rm::RunController& run, std::uintptr_t local) {
    WeskerDodge& d = DodgeOfSeat(run.ActiveSeat());
    d.unit = local;
    d.seconds = run.state().character.build.dodge_seconds;
    if (d.seconds <= 0.0 || !local) return;
    if (d.phase == 1) {
        const bool riding = g_move.move == "dodge";
        const bool playing = !d.move.empty() && g_boss.move == d.move;
        if ((riding || playing) && now - d.phaseAt < kDodgeLongest) return;
        if (playing) EndBossMove(local, "the dodge's time");
        d.phase = 0;
        d.move.clear();
        if (!DodgeFollowUpMay(local)) {
            RM_LOGI("wesker dodge: after the dodge he is not free (%s): no kick or burst%s", engine::CurrentActionName(local).c_str(),
                    d.kickOwed ? " (the kick waits for the next dodge)" : "");
            return;
        }
        if (d.kickOwed && StartSuccessiveKick(now, run, local, d)) return;
        DodgeBurst(now, run, local, "after the dodge (Lv 3)");
        return;
    }
    if (d.phase == 2) {
        const bool playing = g_boss.move == kSuccessiveKick;
        if (playing && now - d.phaseAt < kKickLongest) {
            StepKickLine(local, d);
            return;
        }
        if (playing) EndBossMove(local, "the kick's time");
        if (d.held > 0) RM_LOGI("wesker dodge: the kick's carry held at its end %d ticks", d.held);
        d.phase = 0;
        d.move.clear();
        if (DodgeFollowUpMay(local)) DodgeBurst(now, run, local, "after the kick (Lv 3)");
        return;
    }
    // A hold as it begins, the dodge ready: the dodge, from the one who holds him (a hold it can break, once a hold).
    if (d.askedAt < 0.0 && now >= d.readyAt && !MovePlaying() && g_busy.slot < 0) {
        std::uintptr_t hold = 0;
        if (!PlayerHold(local, hold).empty() && DodgeMayCome(local, d)) {
            d.attacker = HoldGrabber(hold, local);
            d.askedAt = now;
            d.grab = false;
            d.readyAt = now + d.seconds;
            run.GuardUntil(now + kDodgeAskWindow);
        } else if (!hold) {
            d.grabTried = 0;
        }
    }
    if (d.askedAt < 0.0) return;
    if (const double window = d.grab ? kDodgeGrabWindow : kDodgeAskWindow; now - d.askedAt > window) {
        RM_LOGI("wesker dodge: player %d's sidestep did not play within %.1f s (%s)%s", run.ActiveSeat() + 1, window,
                engine::CurrentActionName(local).c_str(), d.grab ? "; the grab was dodged" : "; the blow was dodged");
        d.askedAt = -1.0;
        return;
    }
    // Held: the grabber thrown off (once), the sidestep when he is out of the hold (a release starting in the same tick as the
    // dodge's own hold would lose to it: a creature's 0x83 must follow its grabber's reaction).
    std::uintptr_t hold = 0;
    if (const std::string name = PlayerHold(local, hold); !name.empty()) {
        if (!d.grab) {
            RM_LOGI("wesker dodge: held in %s: the dodge breaks it", name.c_str());
            run.GuardUntil(d.askedAt + kDodgeGrabWindow);  // untouchable through its release too (the second read, 2026-12-29)
        }
        d.grab = true;
        if (!d.attacker) d.attacker = HoldGrabber(hold, local);
        DodgeBreaksGrab(local, d);
        return;
    }
    // His own move pressed since (PressSpecial runs before this): it plays; the blow or the grab was dodged all the same.
    if (MovePlaying() || g_busy.slot >= 0) {
        RM_LOGI("wesker dodge: player %d's sidestep left out: his own move began", run.ActiveSeat() + 1);
        d.askedAt = -1.0;
        return;
    }
    // Out of a hold, its release still playing (a creature's, a chainsaw man's): the sidestep after it, within the window.
    if (!SpecialBlocked(local).empty()) return;
    d.askedAt = -1.0;
    StartWeskerDodge(now, run, local, d);
}
