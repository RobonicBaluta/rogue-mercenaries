// ---- Wesker's taunts (the Wesker and Uroboros Wesker workshop, desk wesker-and-uroboros-wesker, 2026-12-28) -------------------
// The user: "I can't taunt with him, using R3 L3 I get his running that consumes health". L3+R3 is his taunt and nothing else now,
// for all three Weskers (hooks_combat.cpp SetWeskerTauntPatch: the game's health-costing speed dash gone). Their picks: every
// other taunt of his brushes the dust off his shoulder (pl03action 0xBB, Clean Dust, never seen in Mercenaries) in place of the
// beckon the provoke's start plays; in Uroboros' form his taunt is the boss's shield show (the mass wraps him: em82atk 0x01 on
// his body with the arm's 0x01 and the effect em820A). The user's pick there was the mass grown on his left arm too, which the
// game cannot give: its one arm model (em8c00) is a prop on his right side's bones, and no left one exists, so the page's
// fallback. The provoke stays his action, so it counts as a taunt (missions, Bonus Time) and ends with its motion; should the
// motion played over it run on past its length (a looping one), he is put back to relax.
// The provoke's start asks for 0x1BC (slot 1, 0xBC) through the player's motion call, which maps the id per character
// (0x00B7C9D0 -> 0x00B7AC90), so his may be another: the first motion just begun in the provoke is taken as his (its id logged).
// Every Wesker on this PC: its players and the partner's copy (the game plays the copy's provoke here too; each PC counts that
// unit's taunts alike, so both show the same one).
//
// The taunts' set (the Taunts workshop, desk taunts, 2026-12-29, https://claude.ai/artifact/UBjBoKwmkJww11SqCJwSLK): every
// player's provoke in a run's arena plays the taunt asked for (a tap: the set's top one; the wheel's pick; taunt_set.h), or the
// top one when the game started it (RE5's own keyboard taunt), over the provoke's own motion as Wesker's dust is: its list
// bound (the clear pose's BindPoseList), its fit checked, from its start frame, cut at its length (back to relax). OWN TAUNT
// leaves the provoke's own (Wesker's: the dust every other one, as before). The partner's copy here plays the one their PC says
// (the "RMB1" message, else the top one of their set in the lobby's wire, else their own), with its name over their head.
// A taunt with a live enemy within reach keeps the score chain going (RunController::TauntNear; solo here, online the host's).
constexpr const char* kProvokeClass = "cPlAction_pl_act_provoke";
constexpr int kTauntBeckon = 0x1BC;     // what the provoke's start asks for (0x00C8D8E0: slot 1, his action list, 0xBC)
constexpr int kTauntList = 1;           // his action list's slot (pl03action)
constexpr int kTauntDust = 0xBB;        // Clean Dust (150 frames)
constexpr int kUroShowBody = 0x01;      // the boss's Shield on his body (em82atk) ...
constexpr int kUroShowArm = 0x01;       // ... and the arm (em8c_atk)
constexpr int kUroShowEffect = 0x0A;    // ... its effect (em820A)
constexpr float kUroShowSpeed = 1.2f;
constexpr double kTauntWait = 0.3;          // the provoke's own motion waited for this long
constexpr float kTauntFreshFrames = 12.0f;  // a motion this few frames in has just begun: the provoke's own
constexpr double kTauntOverrun = 0.5;       // still in our motion this long past its length: the provoke ended for him

struct WeskerTauntWatch {
    std::uintptr_t unit = 0;
    bool in = false;        // in the provoke last tick
    bool waiting = false;   // ... its own motion not seen yet
    double enteredAt = 0.0;
    int taunts = 0;
    bool armShow = false;   // the form's show plays on the arm (StepUroborosArm leaves it while he taunts)
    int played = -1;        // the motion his taunt plays now (ours, slot << 8 | index) ...
    double endsAt = 0.0;    // ... past its length by then (0: none to watch)
    std::string taunt;      // the set's taunt this provoke plays ("" or kOwnTaunt: the provoke's own)
    std::string sound;      // its own sound, at soundAt (sounds\taunts\<sound>)
    double soundAt = -1.0;
};
std::array<WeskerTauntWatch, 4> g_weskerTaunts{};
int g_weskerTauntGeneration = -1;

// A taunt asked for on this PC (a tap, the wheel), for the provoke that starts next on that player.
struct TauntAsk {
    std::uintptr_t unit = 0;
    std::string id;
    double at = -100.0;
    bool started = false;  // the provoke was started for it (else it waits for the player to stand)
};
std::array<TauntAsk, 4> g_tauntAsks{};
std::array<tauntset::Wheel, 4> g_tauntWheels{};
std::array<unsigned short, 4> g_tauntPadWas{};
std::array<bool, 4> g_tauntDigitsWas{};
std::uint32_t g_tauntSent = 0;  // the message's sequence
// Match the tag to the actor that actually played this taunt, even across a seat replacement.
std::array<tauntset::Tag, 4> g_partnerTauntTags{};

int BindPoseList(std::uintptr_t unit, const rm::crates::Pose& pose, std::string* why);  // clear_pose_borrowed.inc

bool TauntShowsArm(std::uintptr_t unit) {
    for (const WeskerTauntWatch& w : g_weskerTaunts) {
        if (unit != 0 && w.unit == unit && w.in && w.armShow) return true;
    }
    return false;
}

// The form `unit` wears here: this PC's player's, or the partner's copy's (nullptr: himself).
UroborosForm* WornFormOf(std::uintptr_t unit) {
    if (unit != 0 && g_uro.worn && g_uro.player == unit) return &g_uro;
    if (unit != 0 && g_partnerLook.form.worn && g_partnerLook.unit == unit) return &g_partnerLook.form;
    return nullptr;
}

// Our motion (slot, index at speed, from `startFrame`) over his taunt's: its end watched (w.played, w.endsAt; `seconds` > 0 cuts
// it there).
bool PlayTauntMotion(std::uintptr_t unit, WeskerTauntWatch& w, int slot, int index, float speed, double now, float startFrame = 0.0f,
                     double seconds = 0.0) {
    const auto fit = engine::CheckMotion(unit, slot, index);
    if (!fit || fit->bodyTracks == 0 || !engine::PlayMotion(unit, slot, index, kBossMotionBlend, speed, startFrame)) return false;
    w.played = slot << 8 | index;
    if (seconds > 0.0) w.endsAt = now + seconds;
    else w.endsAt = fit->frames > 0.0f ? now + (fit->frames - startFrame) / (60.0 * speed) + kTauntOverrun : 0.0;
    return true;
}

// The set's taunt `id` on `unit`: its list bound, its fit checked, played from its start for its length. "" played; else why not.
std::string PlaySetTaunt(std::uintptr_t unit, WeskerTauntWatch& w, const std::string& id, double now) {
    const rm::crates::Pose* pose = g_crates.cat ? g_crates.cat->FindPose(id) : nullptr;
    if (pose == nullptr) return "not in this catalogue";
    std::string why;
    const int slot = BindPoseList(unit, *pose, &why);
    if (slot < 0) return why;
    const auto fit = engine::CheckMotion(unit, slot, pose->index);
    if (!fit || fit->bodyTracks == 0) return "motion " + std::to_string(pose->index) + " missing in its list";
    if (static_cast<float>(fit->bodyMapped) / static_cast<float>(fit->bodyTracks) < kBossMotionMinFit) return "it does not fit this model";
    const float speed = pose->speed > 0.0f ? pose->speed : 1.0f;
    const float start = pose->start * 60.0f;
    if (!PlayTauntMotion(unit, w, slot, pose->index, speed, now, start, pose->seconds / speed)) return "its motion was refused";
    if (!pose->sound.empty()) {
        w.sound = "sounds\\taunts\\" + pose->sound;
        w.soundAt = now + pose->sound_at;
    }
    return "";
}

// His taunt's own motion just seen: the form's show, every other one the dust. Returns what played ("" none: his own stays).
std::string PlayWeskerTaunt(std::uintptr_t unit, WeskerTauntWatch& w, double now) {
    if (UroborosForm* u = WornFormOf(unit)) {
        if (u->bodyAtk < 0 || !PlayTauntMotion(unit, w, u->bodyAtk, kUroShowBody, kUroShowSpeed, now)) return "";
        if (u->armAtk >= 0 && u->arm && engine::PropAttachedTo(u->arm, unit)) {
            w.armShow = engine::PlayLayerMotion(u->arm, u->armAtk, kUroShowArm, kUroArmBlend, kUroShowSpeed, false);
        }
        UroborosEffect(*u, kUroShowEffect);
        return w.armShow ? "the shield show (body and arm)" : "the shield show (body only)";
    }
    if (w.taunts % 2 != 0) return "";
    return PlayTauntMotion(unit, w, kTauntList, kTauntDust, 1.0f, now) ? "the dust brushed off" : "";
}

// Whether the set plays in this fight: a run's arena here, or an online arena.
bool TauntSetLive() {
    if (!g->match.inMatch || !g_crates.cat) return false;
    if (OnlineArenaOwnsMatch()) return true;
    return g->run->HasActiveRun() && g->run->phase() == rm::Phase::ArenaActive;
}

// This PC's set as worn now.
rm::crates::TauntSet OwnTauntSet() {
    if (!g_crates.cat || !g || !g->run) return {};
    return rm::crates::WornTaunts(*g_crates.cat, g->run->profile(), CratesEverything());
}

std::string TauntName(const std::string& id) {
    if (id.empty() || id == rm::crates::kOwnTaunt) return "OWN TAUNT";
    const rm::crates::Pose* pose = g_crates.cat ? g_crates.cat->FindPose(id) : nullptr;
    return pose != nullptr ? Upper(Plain(pose->name)) : Upper(id);
}

// The taunt this PC's player's provoke plays: the one asked for within tauntset::kAskedFor, else the set's top one.
std::string OwnTauntFor(std::uintptr_t unit, double now) {
    for (TauntAsk& a : g_tauntAsks) {
        if (a.unit == unit && now - a.at <= tauntset::kAskedFor + tauntkey::kKeepSeconds && !a.id.empty()) {
            std::string id = a.id;
            a = {};
            return id;
        }
    }
    const rm::crates::TauntSet set = OwnTauntSet();
    const int top = rm::crates::TapSlot(set);
    return top >= 0 ? set[static_cast<std::size_t>(top)] : std::string(rm::crates::kOwnTaunt);
}

// The partner's copy entered its provoke at `entered`: the taunt it plays (their message, their set's top one, their own).
std::string PartnerTauntFor(int seat, double entered, double now) {
    if (!g_onlineStageStartup) return rm::crates::kOwnTaunt;
    double ago = 0.0;
    const auto heard = netprobe::LatestTaunt(g_onlineStageStartup->epoch, seat, &ago);
    return tauntset::PartnerTaunt(heard, now - ago, entered, netprobe::GroupSize() > 2 ? rm::crates::TauntSet{} : CrateWorn(true).taunts);
}

void DriveWeskerTaunts(double now) {
    if (g_weskerTauntGeneration != g->matchGeneration) {
        g_weskerTaunts = {};
        g_tauntAsks = {};
        g_partnerTauntTags = {};
        g_weskerTauntGeneration = g->matchGeneration;
    }
    if (!g->match.inMatch || !engine::Caps().motions) return;
    const engine::PlayersSnapshot players = engine::ReadPlayers();
    for (WeskerTauntWatch& w : g_weskerTaunts) {  // a player gone: its watch freed
        if (w.unit && std::none_of(players.players.begin(), players.players.end(), [&w](const auto& p) { return p.object == w.unit; })) w = {};
    }
    const auto group = netprobe::CurrentGroup();
    const bool team = !group.Pair() && OnlineArenaOwnsMatch();
    const std::uintptr_t partner = team ? 0 : OnlinePartnerUnit();
    const bool live = TauntSetLive();
    if (team && group.Host() && g_onlineStageStartup) {
        // Forward from the game thread, even if the native provoke hasn't reached the host yet.
        static std::uint64_t epoch = 0;
        static std::array<std::uint32_t, 4> sent{};
        if (epoch != g_onlineStageStartup->epoch) {
            epoch = g_onlineStageStartup->epoch;
            sent = {};
        }
        for (int seat = 1; seat < group.players; ++seat) {
            double ago = 0;
            auto signal = netprobe::LatestTaunt(epoch, seat, &ago);
            if (!signal || signal->sequence == sent[seat] || ago > tauntset::kAskedFor) continue;
            signal->fromHost = true;
            signal->relayedSeat = static_cast<std::uint8_t>(seat);
            if (netprobe::SendTaunt(*signal)) sent[seat] = signal->sequence;
        }
    }
    for (const auto& p : players.players) {
        const std::uintptr_t unit = p.object;
        if (!unit) continue;
        const int seat = team ? group.RunSeat(p.number) : (g->onlineWave.isHost ? 1 : 0);
        if (team && seat < 0) continue;
        const bool remote = team ? seat != group.localRunSeat : unit == partner;
        const bool wesker = engine::CharacterIdForClass(engine::ClassName(unit)) == "wesker";
        if (!wesker && !live) continue;
        WeskerTauntWatch* w = nullptr;
        for (WeskerTauntWatch& k : g_weskerTaunts) {
            if (k.unit == unit) w = &k;
        }
        for (WeskerTauntWatch& k : g_weskerTaunts) {
            if (!w && !k.unit) {
                w = &k;
                w->unit = unit;
            }
        }
        if (!w) continue;
        if (w->soundAt >= 0.0 && now >= w->soundAt) {  // a taunt's own sound, as it comes
            WeskerSound(w->sound.c_str());
            w->soundAt = -1.0;
        }
        const bool in = engine::CurrentActionName(unit) == kProvokeClass;
        if (!in) {
            w->in = w->waiting = w->armShow = false;
            w->played = -1;
            w->endsAt = 0.0;
            w->soundAt = -1.0;
            continue;
        }
        if (!w->in) {
            w->in = w->waiting = true;
            w->enteredAt = now;
            ++w->taunts;
            w->taunt.clear();
            // This PC's player: the taunt asked for (or the set's top one), told to the partner's PC at once (their copy plays it).
            if (live && !remote && !WornFormOf(unit)) {
                w->taunt = OwnTauntFor(unit, now);
                if (OnlineArenaOwnsMatch() && g_onlineStageStartup) {
                    tauntset::Taunt t;
                    t.epoch = g_onlineStageStartup->epoch;
                    t.sequence = ++g_tauntSent;
                    t.fromHost = g->onlineWave.isHost;
                    t.id = w->taunt.empty() ? std::string(rm::crates::kOwnTaunt) : w->taunt;
                    const bool sent = netprobe::SendTaunt(t);
                    static int told = 0;
                    if (told++ < 40) RM_LOGI("taunts: told the partner's PC: %s (%u)%s", t.id.c_str(), t.sequence, sent ? "" : "; not sent (no session)");
                }
            }
        }
        const auto body = engine::ReadBodyMotion(unit);
        if (!w->waiting) {
            // Our motion past its length (or its cut) and he is still in it: the provoke let go of, on his own PC.
            if (w->endsAt > 0.0 && now > w->endsAt) {
                w->endsAt = 0.0;
                if (body && body->id == w->played && !remote) {
                    const bool relaxed = engine::StartAction(unit, re5::off::kPlActRelax, "cPlAction_pl_act_relax");
                    static int told = 0;
                    if (told++ < 60)
                        RM_LOGI("%s: %s's taunt %d still in %04X past its end (frame %.0f of %.0f): %s", wesker ? "wesker taunt" : "taunts",
                                engine::ClassName(unit).c_str(), w->taunts, w->played, body->frame, body->frames, relaxed ? "back to relax" : "relax refused");
                }
            }
            continue;
        }
        const int dust = kTauntList << 8 | kTauntDust;
        if (body && body->id != dust && (body->id == kTauntBeckon || body->frame < kTauntFreshFrames)) {
            w->waiting = false;
            if (live && remote && !WornFormOf(unit)) w->taunt = PartnerTauntFor(seat, w->enteredAt, now);
            std::string played, why;
            const bool own = w->taunt.empty() || w->taunt == rm::crates::kOwnTaunt;
            if (!own && !WornFormOf(unit)) {
                why = PlaySetTaunt(unit, *w, w->taunt, now);
                if (why.empty()) {
                    played = w->taunt;
                    if (remote) g_partnerTauntTags[seat] = {TauntName(w->taunt), now + 1.5, unit};
                }
            }
            if (played.empty() && wesker) played = PlayWeskerTaunt(unit, *w, now);
            static int told = 0;
            if (told++ < 60) {
                RM_LOGI("%s: %s's taunt %d%s (the provoke's motion %04X): %s%s%s", wesker ? "wesker taunt" : "taunts", engine::ClassName(unit).c_str(),
                        w->taunts, remote ? " (the partner's copy)" : "", body->id, played.empty() ? "left as it is" : played.c_str(),
                        why.empty() ? "" : "; the set's not played: ", why.empty() ? "" : (w->taunt + " (" + why + ")").c_str());
            }
            // A live enemy near: the chain kept (solo here; online the host's, online_arena_bonus.inc).
            if (!remote && !OnlineArenaOwnsMatch() && g->run->HasActiveRun()) {
                float at[3];
                UnitPosition(unit, at);
                const float meters = NearestEnemyMeters(at);
                if (g->run->TauntNear(now, meters)) RM_LOGI("taunts: a taunt %.1f m from an enemy keeps the chain", meters);
            }
        } else if (now - w->enteredAt > kTauntWait) {
            w->waiting = false;
            static int told = 0;
            if (told++ < 10) {
                RM_LOGI("%s: %s's taunt %d: no motion of the provoke's seen in %.1f s (body %04X frame %.0f); left as it is",
                        wesker ? "wesker taunt" : "taunts", engine::ClassName(unit).c_str(), w->taunts, kTauntWait, body ? body->id : 0xFFFF, body ? body->frame : -1.0f);
            }
        }
    }
}
