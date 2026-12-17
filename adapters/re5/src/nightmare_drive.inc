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
};
NightmareFight g_nightmareFight;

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
void NightmareHitPlayer(std::uintptr_t attacker, int seat, double now, double& multiplier) {
    const auto* view = NightmareNowOffline();
    if (attacker == 0 || view == nullptr || multiplier <= 0.0) return;
    const NightmareFight& f = NightmareFightNow();
    const bool second = attacker == f.second, boss = attacker == f.boss;
    if (!second && !boss) return;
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

void DriveNightmareFight(double now) {
    const auto* view = NightmareNowOffline();
    if (view == nullptr || !g->match.inMatch) return;
    NightmareFight& f = NightmareFightNow();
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
