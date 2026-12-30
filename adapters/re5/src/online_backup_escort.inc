// An RE5 player number only addresses four entries. Leave human slots and their inventories alone.
// In groups even slot zero can be the only vacancy. Both helpers follow their callers as animated
// model units, with the host alone firing and attributing hits. Their entire lifetime is one arena.
struct BackupEscort {
    int generation = -1;
    std::uint64_t epoch = 0;
    std::uintptr_t parent = 0, body = 0, gun = 0;
    int motion = -1;
    double nextShot = 0.0, settleAt = 0.0, damage = 100.0;
    int shots = 0;

    bool Current(std::uint64_t arena) const {
        return arena && epoch == arena && generation == g->matchGeneration && g->match.inMatch && body;
    }
    void Drop() {
        if (generation == g->matchGeneration && g->match.inMatch && engine::PropAttachedTo(body, parent)) {
            if (engine::PropAttachedTo(gun, body)) engine::DeleteUnit(gun);
            engine::DeleteUnit(body);
        }
        *this = {};
    }

    bool Create(int which, std::uintptr_t player, std::uint64_t arena, double now) {
        Drop();
        if (!player || !arena || !engine::Caps().models || !engine::Caps().motions) return false;
        generation = g->matchGeneration;
        parent = player;
        const auto model = engine::LoadedModel(which ? "pawn\\pl\\pl02\\model\\pl0200" : "pawn\\pl\\pl01\\model\\pl0100");
        const auto list = engine::LoadedMotionList("pawn\\pl\\pl01\\motion\\pl01wp02");
        const auto pistol = engine::LoadedModel("pawn\\wp\\wp02\\model\\wp0200");
        if (model && list && pistol) {
            body = engine::CreateProp(model, parent, -1);
            if (body) motion = engine::BindMotionList(body, list);
            // The common handgun aim and fire motions, checked against both models' bone maps.
            if (motion >= 0 && engine::PlayLayerMotion(body, motion, 0x1a, 0.0f, 1.0f, true))
                gun = engine::CreateProp(pistol, body, -1);
        }
        for (auto held : {model, list, pistol}) if (held) engine::ReleaseResource(held);
        if (!gun) {
            RM_LOGW("online backup: %s escort unavailable (body %d motion %d pistol %d)", AllyName(which),
                    model != 0, motion, pistol != 0);
            Drop();
            return false;
        }
        // Both models' left hand centres in pl01wp02 aim, in centimetres from the root.
        SafeStore<float>(gun + re5::off::kUnitPosition, -16.0f);
        SafeStore<float>(gun + re5::off::kUnitPosition + 4, 141.0f);
        SafeStore<float>(gun + re5::off::kUnitPosition + 8, 48.0f);
        SafeStore<float>(body + re5::off::kUnitPosition, which ? 105.0f : -105.0f);
        SafeStore<float>(body + re5::off::kUnitPosition + 8, -40.0f);
        nextShot = now + 0.55;
        epoch = arena;
        return true;
    }

    void Tick(int which, int caller, double now) {
        if (!Current(epoch) || !g_onlineStageStartup || epoch != g_onlineStageStartup->epoch ||
            !OnlineArenaOwnsMatch() || g->onlineWave.displayPhase != 1 || !engine::PropAttachedTo(body, parent)) {
            Drop();
            return;
        }
        if (settleAt && now >= settleAt) {
            engine::PlayLayerMotion(body, motion, 0x1a, 3.0f, 1.0f, true);
            settleAt = 0.0;
        }
        if (now < nextShot) return;
        nextShot = now + 0.25;
        auto& combat = g_onlineStageCombat;
        const bool host = g->onlineWave.isHost;
        if (host && (!OnlineHostSpecialsSession() || !combat.started || combat.aborted || combat.cleared ||
                     !combat.context.HasSeat(caller) || !combat.tracker || combat.context.actors[caller].object != parent)) return;
        float here[3];
        if (!engine::UnitWorldPosition(body, here)) return;
        for (const auto& [enemy, distance] : EnemiesNear(here, 1800.0f, 0)) {
            if (host && (!combat.tracker->Find(enemy) || BossIsDown(enemy))) continue;
            float target[3], local[3];
            UnitPosition(enemy, target);
            if (!OpenToPlayer({here[0], here[1], here[2]}, {target[0], target[1], target[2]}) ||
                !ToParentFrame(parent, {target[0], target[1], target[2]}, local)) continue;
            const float half = 0.5f * std::atan2(local[0] - (which ? 105.0f : -105.0f), local[2] + 40.0f);
            SafeStore<float>(body + re5::off::kUnitRotation + 4, std::sin(half));
            SafeStore<float>(body + re5::off::kUnitRotation + 12, std::cos(half));
            engine::PlayLayerMotion(body, motion, 0x1d, 2.0f, 1.0f, false);
            settleAt = now + 0.38;
            nextShot = now + 1.25;
            // Guests animate the shot only. The same owner path as other host-applied mod damage
            // supplies the kill, Tag Team, and boss-hit credit. Never enqueue a guest attack here.
            if (host) {
                const int before = std::exchange(g_procSeat, caller);
                const auto live = engine::ReadHp(enemy);
                const bool hit = ElementDamage(enemy, damage, now, Reaction::Flyoff);
                g_procSeat = before;
                if (hit && live && live->hp > 0 && caller >= 0 && caller < combat.context.players) {
                    const auto after = engine::ReadHp(enemy);
                    if (after) combat.personal[caller].Damage(std::clamp(live->hp - after->hp, 0, live->hp), now);
                }
                if (hit && ++shots <= 3)
                    RM_LOGI("online backup: host: %s covers P%d, shot %d (%.1f m)", AllyName(which), caller + 1, shots, distance * 0.01f);
            }
            break;
        }
    }
};
std::array<BackupEscort, 2> g_escorts;
void DriveBackupEscorts(double now) {
    for (int i = 0; i < 2; ++i)
        if (g_escorts[i].body) g_escorts[i].Tick(i, g_onlineAllies[i].seat, now);
}

bool BackupPresent(int which) {
    return PartnerOut(which) || (g_onlineStageStartup && g_escorts[which].Current(g_onlineStageStartup->epoch));
}

bool AddEscort(int which, int seat, std::uintptr_t player, double now) {
    if (!g_onlineStageStartup || !g_escorts[which].Create(which, player, g_onlineStageStartup->epoch, now)) return false;
    auto& a = g_onlineAllies[which];
    a.epoch = g_onlineStageStartup->epoch;
    a.seat = seat;
    a.slot = netprobe::CompanionSlot(which);
    if (auto* session = OnlineHostSpecialsSession()) {
        session->WithSeatRun(seat, [&](rm::RunController& run) {
            const int slot = run.MoveSlotOf("backup");
            if (slot < 0 || run.MoveLevel(slot) < 1) return;
            if (const auto* best = run.BestGun()) g_escorts[which].damage *= run.GunShare(*best);
        });
    }
    g->notice = std::string(AllyCaps(which)) + " COVERS P" + std::to_string(seat + 1) + " THIS ARENA";
    g->noticeUntil = now + 2.5;
    RM_LOGI("online backup: %s: %s escort for P%d (no player slot)", g->onlineWave.isHost ? "host" : "guest", AllyName(which), seat + 1);
    return true;
}
