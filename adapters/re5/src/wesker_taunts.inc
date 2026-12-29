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
};
std::array<WeskerTauntWatch, 4> g_weskerTaunts{};
int g_weskerTauntGeneration = -1;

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

// Our motion (slot, index at speed) over his taunt's: its end watched (w.played, w.endsAt).
bool PlayTauntMotion(std::uintptr_t unit, WeskerTauntWatch& w, int slot, int index, float speed, double now) {
    const auto fit = engine::CheckMotion(unit, slot, index);
    if (!fit || fit->bodyTracks == 0 || !engine::PlayMotion(unit, slot, index, kBossMotionBlend, speed)) return false;
    w.played = slot << 8 | index;
    w.endsAt = fit->frames > 0.0f ? now + fit->frames / (60.0 * speed) + kTauntOverrun : 0.0;
    return true;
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

void DriveWeskerTaunts(double now) {
    if (g_weskerTauntGeneration != g->matchGeneration) {
        g_weskerTaunts = {};
        g_weskerTauntGeneration = g->matchGeneration;
    }
    if (!g->match.inMatch || !engine::Caps().motions) return;
    const engine::PlayersSnapshot players = engine::ReadPlayers();
    for (WeskerTauntWatch& w : g_weskerTaunts) {  // a player gone: its watch freed
        if (w.unit && std::none_of(players.players.begin(), players.players.end(), [&w](const auto& p) { return p.object == w.unit; })) w = {};
    }
    const std::uintptr_t partner = OnlinePartnerUnit();
    for (const auto& p : players.players) {
        const std::uintptr_t unit = p.object;
        if (!unit || engine::CharacterIdForClass(engine::ClassName(unit)) != "wesker") continue;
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
        const bool in = engine::CurrentActionName(unit) == kProvokeClass;
        if (!in) {
            w->in = w->waiting = w->armShow = false;
            w->played = -1;
            w->endsAt = 0.0;
            continue;
        }
        if (!w->in) {
            w->in = w->waiting = true;
            w->enteredAt = now;
            ++w->taunts;
        }
        const auto body = engine::ReadBodyMotion(unit);
        if (!w->waiting) {
            // Our motion past its length and he is still in it: the provoke (which ends with its motion) let go of, on his own PC.
            if (w->endsAt > 0.0 && now > w->endsAt) {
                w->endsAt = 0.0;
                if (body && body->id == w->played && unit != partner) {
                    const bool relaxed = engine::StartAction(unit, re5::off::kPlActRelax, "cPlAction_pl_act_relax");
                    RM_LOGI("wesker taunt: %s's taunt %d still in %04X past its end (frame %.0f of %.0f): %s", engine::ClassName(unit).c_str(),
                            w->taunts, w->played, body->frame, body->frames, relaxed ? "back to relax" : "relax refused");
                }
            }
            continue;
        }
        const int dust = kTauntList << 8 | kTauntDust;
        if (body && body->id != dust && (body->id == kTauntBeckon || body->frame < kTauntFreshFrames)) {
            w->waiting = false;
            const std::string played = PlayWeskerTaunt(unit, *w, now);
            static int told = 0;
            if (told++ < 30) {
                RM_LOGI("wesker taunt: %s's taunt %d%s (his provoke's motion %04X): %s", engine::ClassName(unit).c_str(), w->taunts,
                        unit == partner ? " (the partner's copy)" : "", body->id, played.empty() ? "left as it is" : played.c_str());
            }
        } else if (now - w->enteredAt > kTauntWait) {
            w->waiting = false;
            static int told = 0;
            if (told++ < 10) {
                RM_LOGI("wesker taunt: %s's taunt %d: no motion of the provoke's seen in %.1f s (body %04X frame %.0f); left as it is",
                        engine::ClassName(unit).c_str(), w->taunts, kTauntWait, body ? body->id : 0xFFFF, body ? body->frame : -1.0f);
            }
        }
    }
}
