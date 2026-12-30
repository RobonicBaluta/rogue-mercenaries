// Only helpers beyond RE5's four players need this controller. The host walks the level,
// selects a visible enemy and confirms damage. Guests display the poses in its heartbeat.
struct BackupFighter {
    using Point = backup_ai::Point;
    using Action = backup_ai::Action;
    backup_ai::Fighter ai;
    Point shown{};
    std::uintptr_t body = 0, model = 0, pistol = 0;
    std::uint64_t epoch = 0;
    int generation = -1, motion = -1, playing = -1, hits = 0;
    double damage = 100.0, lastTick = 0.0, lastThink = 0.0, fireUntil = 0.0, runUntil = 0.0;
    std::uint8_t shownShots = 0;

    bool Current(std::uint64_t arena) const {
        return arena && epoch == arena && generation == g->matchGeneration && g->match.inMatch &&
               engine::WorldPropMatches(body, model) && engine::PropAttachedTo(pistol, body);
    }

    void Drop() {
        if (generation == g->matchGeneration && g->match.inMatch && engine::WorldPropMatches(body, model)) {
            if (engine::PropAttachedTo(pistol, body)) engine::DeleteUnit(pistol);
            engine::DeleteUnit(body);
        }
        *this = {};
    }

    static std::optional<Point> Walk(const Point& from, float dx, float dz, float distance) {
        Point to{};
        std::string why;
        if (ClearDistance(from.data(), dx, dz, distance, to.data(), why) < 1.0f || !backup_ai::InBounds(to))
            return std::nullopt;
        return to;
    }

    // Find actual ground beside the caller, including when one side faces a wall.
    static std::optional<Point> Beside(int which, const Point& caller, float facing) {
        const float side = which ? 1.0f : -1.0f;
        for (const float angle : {side * 1.9f, -side * 1.9f, 3.14f, 0.0f}) {
            const auto to = Walk(caller, std::sin(facing + angle), std::cos(facing + angle), 155.0f);
            if (to && backup_ai::Distance(*to, caller) >= 70.0f) return to;
        }
        return std::nullopt;
    }

    void Display(double now) {
        const auto& state = ai.state;
        const float dt = static_cast<float>(std::clamp(now - lastTick, 0.0, 0.2));
        lastTick = now;
        const float gap = backup_ai::Distance(shown, state.at);
        const float share = gap > 800.0f || gap < 1.0f ? 1.0f : std::min(1.0f, dt * 500.0f / gap);
        for (int k = 0; k < 3; ++k) shown[k] += share * (state.at[k] - shown[k]);
        const float half = state.yaw * 0.5f;
        const float q[] = {0.0f, std::sin(half), 0.0f, std::cos(half)};
        SafeWrite(body + re5::off::kUnitPosition, shown.data(), sizeof(shown));
        SafeWrite(body + re5::off::kUnitRotation, q, sizeof(q));
        if (shownShots != state.shots) {
            shownShots = state.shots;
            fireUntil = now + 0.38;
        }
        // Keep the run looping between decisions, but stop if the host stops reporting movement.
        if (gap > 1.0f) runUntil = now + 0.16;
        const int action = now < fireUntil ? 0x1d : state.action == Action::Reload ? 0x20 :
                           state.action == Action::Run && now < runUntil ? 0x04 : 0x1a;
        if (action == playing) return;
        if (engine::PlayLayerMotion(body, motion, action, 3.0f, 1.0f, action == 0x04 || action == 0x1a)) {
            playing = action;
            // Offsets are relative to the fighter's own root. Only her gun is attached.
            const Point grip = action == 0x04 ? Point{-24, 100, 25} : Point{-16, 141, 48};
            SafeWrite(pistol + re5::off::kUnitPosition, grip.data(), sizeof(grip));
        }
    }

    bool Create(int which, int seat, std::uint64_t arena, const backup_ai::State& start, double now) {
        Drop();
        if (!arena || !engine::Caps().models || !engine::Caps().motions) return false;
        epoch = arena;
        generation = g->matchGeneration;
        model = engine::LoadedModel(which ? "pawn\\pl\\pl02\\model\\pl0200" : "pawn\\pl\\pl01\\model\\pl0100");
        const auto list = engine::LoadedMotionList("pawn\\pl\\pl01\\motion\\pl01wp02");
        const auto gun = engine::LoadedModel("pawn\\wp\\wp02\\model\\wp0200");
        if (model && list && gun) {
            body = engine::CreateWorldProp(model);
            if (body) motion = engine::BindMotionList(body, list);
            if (motion >= 0) pistol = engine::CreateProp(gun, body, -1);
        }
        // The units and their motion slots now hold the resources. model is an identity check only.
        for (auto held : {model, list, gun}) if (held) engine::ReleaseResource(held);
        ai.state = start;
        shownShots = start.shots;
        shown = start.at;
        lastTick = lastThink = now;
        ai.nextShot = now + 0.5;
        if (Current(arena)) Display(now);
        if (playing < 0) {
            RM_LOGW("online backup: %s could not start (model %d, motion %d, pistol %d)", AllyName(which), model != 0, motion, pistol != 0);
            Drop();
            return false;
        }
        RM_LOGI("online backup: %s: %s independent fighter for P%d at %.0f %.0f %.0f",
                g->onlineWave.isHost ? "host" : "guest", AllyName(which), seat + 1, shown[0], shown[1], shown[2]);
        return true;
    }

    void Think(int which, int seat, double now, const std::optional<Point>& teammate) {
        auto& combat = g_onlineStageCombat;
        if (!OnlineHostSpecialsSession() || !combat.started || combat.aborted || combat.cleared ||
            !combat.context.HasSeat(seat) || !combat.tracker) return;
        const auto owner = combat.context.actors[seat].object;
        Point caller{};
        if (!owner || !SafeRead(owner + re5::off::kUnitPosition, caller) || !backup_ai::InBounds(caller)) return;
        const float elapsed = static_cast<float>(now - lastThink);
        lastThink = now;
        const Point& at = ai.state.at;
        // Regroup after ladders, jumps or getting stuck on scenery. Never copy the caller's transform.
        if (std::abs(at[1] - caller[1]) > 350.0f || backup_ai::Distance(at, caller) > 1600.0f ||
            (ai.blockedSince >= 0 && now - ai.blockedSince > 2.0)) {
            if (const auto place = Beside(which, caller, ai.state.yaw)) {
                ai.state.at = shown = *place;
                ai.blockedSince = -1.0;
            }
        }
        std::uintptr_t enemy = 0;
        std::optional<Point> target;
        // A guarded or paused champion refuses damage. Let his guards be valid targets.
        for (const auto& candidate : EnemiesNear(at.data(), 1800.0f, OnlineGuardedChampion())) {
            const auto unit = candidate.first;
            if (!combat.tracker->Find(unit) || BossIsDown(unit)) continue;
            Point feet{};
            if (!SafeRead(unit + re5::off::kUnitPosition, feet) || !backup_ai::InBounds(feet)) continue;
            const float from[] = {at[0], at[1] + 140, at[2]}, to[] = {feet[0], feet[1] + 110, feet[2]};
            const auto wall = engine::CastSegment(from, to, engine::StageMesh::Seen);
            if (!wall || wall->flags) continue;
            enemy = unit;
            target = feet;
            break;
        }
        if (ai.Move(caller, target, elapsed, now, Walk, teammate) || !target) return;
        ai.Fire(*target, now, [&] {
            const auto before = engine::ReadHp(enemy);
            if (!before || before->hp <= 0) return false;
            const int previous = std::exchange(g_procSeat, seat);
            const bool hit = ElementDamage(enemy, damage, now, Reaction::Flyoff);
            g_procSeat = previous;
            const auto after = engine::ReadHp(enemy);
            if (!hit || !after || after->hp >= before->hp) return false;
            const int removed = before->hp - std::max(0, after->hp);
            combat.personal[seat].Damage(removed, now);
            if (++hits <= 6)
                RM_LOGI("online backup: host: %s for P%d hit %s hp %d -> %d from %.1f m", AllyName(which), seat + 1,
                        engine::ClassName(enemy).c_str(), before->hp, after->hp, backup_ai::Distance(at, *target) * 0.01f);
            return true;
        });
    }
};

std::array<BackupFighter, 2> g_backupFighters;

bool BackupPresent(int which) {
    return PartnerOut(which) || (g_onlineStageStartup && g_backupFighters[which].Current(g_onlineStageStartup->epoch));
}

void DriveBackupFighters(double now) {
    for (int which = 0; which < 2; ++which) {
        auto& f = g_backupFighters[which];
        if (!f.body) continue;
        if (!g_onlineStageStartup || !f.Current(g_onlineStageStartup->epoch) ||
            !OnlineArenaOwnsMatch() || g->onlineWave.displayPhase != 1) {
            f.Drop();
            continue;
        }
        if (g->onlineWave.isHost && now - f.lastThink >= 0.1) {
            std::optional<backup_ai::Point> teammate;
            if (which == 1) {
                if (g_backupFighters[0].Current(f.epoch)) teammate = g_backupFighters[0].ai.state.at;
                else if (PartnerOut(0)) {
                    backup_ai::Point at{};
                    if (SafeRead(g_partners[0].unit + re5::off::kUnitPosition, at) && backup_ai::InBounds(at)) teammate = at;
                }
            }
            f.Think(which, g_onlineAllies[which].seat, now, teammate);
        }
        f.Display(now);
    }
}
