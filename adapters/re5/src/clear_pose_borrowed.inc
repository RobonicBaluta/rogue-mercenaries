// ---- A stage clear pose bought for Credits (rm/crates.h Pose; desk card shop, the user's answer k-pose "do" on the Credits Shop
// and Crate workshop, 2026-12-27: "another character's taunt or a boss's move as the arena ends; the partner sees it online") ----
// Player 1's pose, in place of their own taunt: its list (the mod's copy, rmPose_<id>.arc, loaded with the stage:
// UpdateModRedirects, UpdatePreloads) bound to a free slot, its fit checked (kBossMotionMinFit, as the borrowed moves), the
// player put in the hold (kHoldClass: no motion of its own) and the motion played on the body; after its length (or its last
// frame) back to relax. Anything missing or refused: the character's own taunt, with a line saying why (twice at most a why).
// Online the hold is what the partner's PC sees of it (no motion), so there the partner's copy plays it too: the partner's pose
// (their lobby wire, crates_drive.inc) on their copy once it is in the hold as this PC's beat runs.
struct ClearPoseMotion {
    bool on = false;          // asked for: the hold, then the motion
    bool playing = false;
    std::uintptr_t unit = 0;
    std::string pose;
    int slot = -1;
    int index = 0;
    float speed = 1.0f;
    float start = 0.0f;       // its first frame (a taunt cut from a long idle)
    double seconds = 0.0;
    double askedAt = 0.0, retryAt = 0.0, playAt = 0.0;
};
ClearPoseMotion g_clearPoseMotion;
// After a pose ends, for a little while: a hold the game takes late (a request still waiting as it ended) is ended too, so
// player 1 is never left in it (GuardClearPoseHold).
struct PoseHoldGuard {
    std::uintptr_t unit = 0;
    double until = 0.0;
};
PoseHoldGuard g_poseHoldGuard;

struct PartnerPoseState {
    double beatAt = -1.0;     // the beat it played in (once a beat)
    double watchedAt = -1.0;  // the beat whose window it was watched in (a line when the copy never showed the hold)
    std::string lastAction;   // the copy's action as last seen in that window
    std::uintptr_t unit = 0;
    int slot = -1, index = 0;
    double playAt = 0.0;
    double seconds = 0.0;
    bool playing = false;
    std::string pose;
};
PartnerPoseState g_partnerPose;

// The pose's list bound on `unit`: its slot, or -1 (`why` says why).
int BindPoseList(std::uintptr_t unit, const rm::crates::Pose& pose, std::string* why) {
    const std::string archive = rm::crates::PoseArchiveName(pose);
    if (resources::Available() && !resources::ArchiveLoaded(archive)) {
        *why = archive + " not loaded (built the first time it is worn, it loads with the next arena)";
        return -1;
    }
    const std::string path = rm::crates::PoseListPath(pose);
    const std::uintptr_t list = engine::LoadedMotionList(path.c_str());
    if (!list) {
        *why = path + " not in memory";
        return -1;
    }
    const int slot = engine::BindMotionList(unit, list);
    engine::ReleaseResource(list);  // the slot holds its own reference now
    if (slot < 0) *why = "no free motion list slot";
    return slot;
}

// Player 1 calm at the clear: their pose starts (the hold asked for), true; false: their own taunt (said why).
bool StartClearPoseMotion(std::uintptr_t unit, double now) {
    g_clearPoseMotion = {};
    if (!g_crates.cat || !unit) return false;
    const std::string id = CrateWorn(false).pose;
    const rm::crates::Pose* pose = id.empty() ? nullptr : g_crates.cat->FindPose(id);
    if (pose == nullptr) return false;
    const auto refuse = [&](const std::string& why) {
        static std::map<std::string, int> said;
        if (said[id + why]++ < 2) RM_LOGI("clear pose: %s not played (%s); the character's own taunt", id.c_str(), why.c_str());
        return false;
    };
    if (!engine::Caps().motions) return refuse("motion signatures missing");
    std::string why;
    const int slot = BindPoseList(unit, *pose, &why);
    if (slot < 0) return refuse(why);
    const auto fit = engine::CheckMotion(unit, slot, pose->index);
    if (!fit || fit->bodyTracks == 0) return refuse("motion " + std::to_string(pose->index) + " missing in its list");
    const float share = static_cast<float>(fit->bodyMapped) / static_cast<float>(fit->bodyTracks);
    static std::set<std::string> logged;
    if (logged.insert(id + engine::ClassName(unit)).second) {
        RM_LOGI("clear pose: %s (%s %02X): %d of %d body tracks and %d of %d in all reach %s's joints, %.0f frames (slot %d)", id.c_str(),
                pose->list.c_str(), pose->index, fit->bodyMapped, fit->bodyTracks, fit->mapped, fit->tracks, engine::ClassName(unit).c_str(), fit->frames,
                slot);
    }
    if (share < kBossMotionMinFit) return refuse("it does not fit " + engine::ClassName(unit) + "'s model");
    engine::EnsureHoldStartClearsDone(unit);
    if (!engine::StartAction(unit, re5::off::kPlActHold, kHoldClass)) return refuse("the hold was refused");
    ClearActionDone(unit);
    ClearPoseMotion& m = g_clearPoseMotion;
    m.on = true;
    m.unit = unit;
    m.pose = id;
    m.slot = slot;
    m.index = pose->index;
    m.speed = pose->speed > 0.0f ? pose->speed : 1.0f;
    m.start = pose->start * 60.0f;
    m.seconds = std::clamp(static_cast<double>(pose->seconds) / m.speed, 0.5, clearpose::kMaxSeconds - 0.5);
    m.askedAt = now;
    m.retryAt = now;
    return true;
}

// Ends player 1's pose: back to relax (else wait) when still in the hold, so the hold never stays.
void EndClearPoseMotion(const char* why) {
    ClearPoseMotion& m = g_clearPoseMotion;
    if (!m.on) return;
    std::string back = "left to the game";
    const bool here = m.unit && g->match.inMatch && engine::LocalPlayer() != 0;  // not a player gone with the match
    if (here) g_poseHoldGuard = {m.unit, Now() + 1.5};
    if (here && engine::CurrentActionName(m.unit) == kHoldClass) {
        if (engine::StartAction(m.unit, re5::off::kPlActRelax, "cPlAction_pl_act_relax")) back = "back to relax";
        else if (engine::StartAction(m.unit, 0, "cPlAction_pl_act_wait")) back = "relax refused, back to wait";
        else back = "relax and wait refused";
    }
    RM_LOGI("clear pose: %s over (%s) after %.2f s; %s", m.pose.c_str(), why, m.playing ? Now() - m.playAt : 0.0, back.c_str());
    m = {};
}

// Each tick while player 1 poses: the motion once the hold runs (the hold asked again for a little while), its end.
void StepClearPoseMotion(double now, const std::string& action) {
    ClearPoseMotion& m = g_clearPoseMotion;
    if (!m.on) return;
    if (!m.playing) {
        if (action == kHoldClass) {
            if (!PlayBorrowedMotion(m.unit, m.slot, m.index, m.speed, m.start)) {
                EndClearPoseMotion("its motion was refused");
                return;
            }
            m.playing = true;
            m.playAt = now;
            RM_LOGI("clear pose: %s plays (motion %02X, slot %d, %.1f s), %.2f s after the hold was asked for", m.pose.c_str(), m.index, m.slot,
                    m.seconds, now - m.askedAt);
            return;
        }
        ClearActionDone(m.unit);
        if (now - m.askedAt > kBossHoldWait) {
            EndClearPoseMotion(("the hold never started: " + action).c_str());
            return;
        }
        if (now - m.retryAt >= kBossHoldRetry && clearpose::Calm(action)) {
            m.retryAt = now;
            if (engine::StartAction(m.unit, re5::off::kPlActHold, kHoldClass)) ClearActionDone(m.unit);
        }
        return;
    }
    if (action != kHoldClass) {
        EndClearPoseMotion(("interrupted: " + action).c_str());
        return;
    }
    const auto body = engine::ReadBodyMotion(m.unit);
    const bool ours = body && body->id == (m.slot << 8 | m.index);
    if (!ours && now - m.playAt > 0.25) {
        EndClearPoseMotion("another motion took over");
        return;
    }
    if (now - m.playAt >= m.seconds || (ours && body->frames > 0.0f && body->frame >= body->frames - 1.0f)) EndClearPoseMotion("done");
}

// Online: the partner's pose on their copy here, once their copy is in the hold while this PC's beat runs (their PC's beat begins
// as its results do, as this one's). Best effort: their copy's own motion taking over ends it.
void DrivePartnerClearPose(double now) {
    PartnerPoseState& p = g_partnerPose;
    const ClearPoseState& s = g_clearPose;
    if (p.playing) {
        const auto body = p.unit ? engine::ReadBodyMotion(p.unit) : std::nullopt;
        const bool ours = body && body->id == (p.slot << 8 | p.index);
        if ((!ours && now - p.playAt > 0.25) || now - p.playAt >= p.seconds) {
            RM_LOGI("partner look: their pose %s over on the copy after %.2f s (%s)", p.pose.c_str(), now - p.playAt,
                    ours ? "its length" : "the copy's own motion took over");
            p.playing = false;
        }
        return;
    }
    // The window: this PC's beat, from its start for kMaxSeconds (it may end sooner here than theirs).
    if (!s.online || s.beat.at <= 0.0 || p.beatAt == s.beat.at || !g_crates.cat) return;
    const std::string id = CrateWorn(true).pose;
    const rm::crates::Pose* pose = id.empty() ? nullptr : g_crates.cat->FindPose(id);
    if (pose == nullptr) return;
    if (now - s.beat.at > clearpose::kMaxSeconds) {
        if (p.watchedAt == s.beat.at) {
            RM_LOGI("partner look: their pose %s not played on the copy: it never showed the hold in this PC's beat (last %s)", id.c_str(),
                    p.lastAction.empty() ? "not seen" : p.lastAction.c_str());
        }
        p.beatAt = s.beat.at;
        return;
    }
    const std::uintptr_t unit = OnlinePartnerUnit();
    if (!unit || !engine::Caps().motions) return;
    p.watchedAt = s.beat.at;
    p.lastAction = engine::CurrentActionName(unit);
    if (p.lastAction != kHoldClass) return;
    p.beatAt = s.beat.at;
    std::string why;
    const int slot = BindPoseList(unit, *pose, &why);
    const auto fit = slot >= 0 ? engine::CheckMotion(unit, slot, pose->index) : std::nullopt;
    const float share = fit && fit->bodyTracks > 0 ? static_cast<float>(fit->bodyMapped) / static_cast<float>(fit->bodyTracks) : 0.0f;
    if (slot < 0 || share < kBossMotionMinFit) {
        static int told = 0;
        if (told++ < 6)
            RM_LOGI("partner look: their pose %s not played on the copy (%s)", id.c_str(),
                    slot < 0 ? why.c_str() : "it does not fit their model here");
        return;
    }
    if (!PlayBorrowedMotion(unit, slot, pose->index, pose->speed > 0.0f ? pose->speed : 1.0f, pose->start * 60.0f)) {
        RM_LOGI("partner look: their pose %s refused on the copy", id.c_str());
        return;
    }
    p.unit = unit;
    p.slot = slot;
    p.index = pose->index;
    p.pose = id;
    p.seconds = std::clamp(static_cast<double>(pose->seconds) / (pose->speed > 0.0f ? pose->speed : 1.0f), 0.5, clearpose::kMaxSeconds);
    p.playAt = now;
    p.playing = true;
    RM_LOGI("partner look: their pose %s plays on the copy (motion %02X, slot %d), %.2f s into this PC's beat", id.c_str(), pose->index, slot,
            s.beat.Since(now));
}

// Each tick: for 1.5 s after a pose ended, its player found in the hold (a request the game took after the end) goes back to
// relax; never during a borrowed move of the mod's own (BossMoveActive), whose hold it is.
void GuardClearPoseHold(double now) {
    PoseHoldGuard& h = g_poseHoldGuard;
    if (!h.unit) return;
    if (now > h.until || !g->match.inMatch || g_clearPoseMotion.on) {
        h = {};
        return;
    }
    if (BossMoveActive() || engine::CurrentActionName(h.unit) != kHoldClass) return;
    const bool relaxed = engine::StartAction(h.unit, re5::off::kPlActRelax, "cPlAction_pl_act_relax") ||
                         engine::StartAction(h.unit, 0, "cPlAction_pl_act_wait");
    RM_LOGI("clear pose: the hold came after the pose was over: %s", relaxed ? "ended (back to relax)" : "relax and wait refused");
    if (relaxed) h = {};
}
