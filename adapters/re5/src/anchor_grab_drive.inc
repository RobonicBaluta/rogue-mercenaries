// ---- The anchor monster's grab, mashed out of (rm/grab_mash.h; economy.json anchor_grab) ----------------------------------
// The New Maps and Arenas workshop, 2026-12-15 ("anchor": mash out, about half your health, too slow kills; Zard on the Discord:
// "that anchor guy isnt programmed for single player he just instakills no mash if you get grabbed"). Lost in Nightmares'
// Executioner (uEm27) catches with cEm20ActAtkExecCatch (its action 0x30): the player goes into cEm20ActAtkExecCatch_PL, the
// other players get the prompt to free them, and after 4.2, 3.5, 3.0 or 2.5 s by difficulty (0x00F7417C, from 0x0086F1D0) it
// goes on to cEm20ActAtkExecKill, which kills past any health. Here each press of A (the keyboard's F) counts while the catch
// lasts; enough of them and the grabber is thrown off with its own reaction, as Iron Grip does it (DriveGrabBreak): the hold's
// update (0x00875A90) sees the action gone and gives the player the game's own escape (cEm20ActAtkHangingEscape_PL). A
// partner's rescue still works, and too few presses leave the game to it. What it costs is a hit like any other to the run
// (Untouched, the style gauge, the charms a hit ends). Solo and split screen, and online since 2026-12-28 (desk
// next-things-for-online's fixes: the Executioner breaks in there since 2026-12-23, and his catch killed with no card): each
// PC its own player, its grabber the one its hold names (the host's own, the guest's copy, as the guest's Iron Grip frees
// itself), the hit the session's to count (it sees the health drop).
// Included by mod.cpp after DriveGrabBreak and DrawPadButton, which it uses; drawn by DrawAnchorGrabs.

constexpr char kAnchorCatch[] = "cEm20ActAtkExecCatch_PL";
constexpr int kMashKey = 0x21;             // DIK_F
constexpr unsigned kMashPad = 0x1000;      // XInput A
constexpr double kMashShownAfter = 0.1;    // a build that breaks grabs is out by then: no card for it
struct AnchorGrab {
    rm::GrabMash mash;
    std::uintptr_t action = 0;  // the hold it is for
    std::uintptr_t grabber = 0;
    double since = 0.0;
    bool over = false;          // freed, or no way to free them
};
std::array<AnchorGrab, 2> g_anchorGrabs;  // by seat

// M10: player 1 has the DirectInput pad and their XInput pad, player 2 their pad; the keyboard is KeyboardSeat()'s.
bool MashDown(int seat) {
    if (seat == KeyboardSeat() && RawKeyDown(kMashKey)) return true;
    if (g->run->SeatCount() > 1) {
        const int user = PadUserOfSeat(seat);
        if (user >= 0 && (RawXInputButtonsOf(user) & kMashPad) != 0) return true;
        // Player 2's XInput pad may be the DirectInput one too: its A is not player 1's.
        if (seat == 0 && PadUserOfSeat(1) >= 0 && (RawXInputButtonsOf(PadUserOfSeat(1)) & kMashPad) != 0) return false;
    } else {
        for (int user = 0; user < 4; ++user) {
            if ((RawXInputButtonsOf(user) & kMashPad) != 0) return true;
        }
    }
    const auto a = g_joypadButtons.find("A");
    return seat == 0 && a != g_joypadButtons.end() && RawJoyButton(a->second);
}

// In each player's own turn, after DriveGrabBreak (a build that breaks grabs is out at once and for nothing).
void DriveAnchorGrab(double now) {
    const auto& cfg = g->content->economy().anchor_grab;
    const bool online = OnlineArenaOwnsMatch();
    const int seat = online ? 0 : std::clamp(g->run->ActiveSeat(), 0, 1);
    AnchorGrab& s = g_anchorGrabs[static_cast<std::size_t>(seat)];
    const auto local = cfg.enabled && g->match.inMatch && (online || g->run->HasActiveRun()) ? engine::LocalPlayer() : 0;
    const auto action = local ? ReadOr<std::uintptr_t>(local + re5::off::kPlayerAction, 0) : 0;
    const std::string name = action ? engine::ClassName(action) : std::string();
    if (name != kAnchorCatch) {
        if (s.action != 0 && !s.over) {
            RM_LOGI("anchor grab: player %d at %d of %d presses after %.1f s: now %s", seat + 1, s.mash.Had(), cfg.presses, now - s.since,
                    name.empty() ? "no action" : name.c_str());
        }
        if (s.action != 0) s = {};
        return;
    }
    if (action != s.action) {
        s = {};
        s.mash = rm::GrabMash(cfg.presses);
        s.action = action;
        s.grabber = ReadOr<std::uintptr_t>(action + kHoldGrabber, 0);
        s.since = now;
        RM_LOGI("anchor grab: player %d caught by %s: %d presses to get out", seat + 1,
                s.grabber ? engine::ClassName(s.grabber).c_str() : "no one", cfg.presses);
    }
    if (s.over) return;
    if (GamePaused()) {
        s.mash.Rest();  // the A that closes the pause menu is no press
        return;
    }
    s.mash.Look(MashDown(seat));
    if (!s.mash.Free()) return;
    s.over = true;
    const std::string cls = s.grabber ? engine::ClassName(s.grabber) : std::string();
    const auto family = std::find_if(std::begin(kGrabFamilies), std::end(kGrabFamilies),
                                     [](const GrabFamily& f) { return std::string_view(f.family) == "cEm20"; });
    const std::string reaction =
        cls.rfind("uEm", 0) == 0 && family != std::end(kGrabFamilies) ? StartGrabberReaction(s.grabber, *family) : std::string();
    if (reaction.empty()) {
        RM_LOGW("anchor grab: player %d mashed out, but %s started no reaction: left to the game", seat + 1, cls.empty() ? "no grabber" : cls.c_str());
        return;
    }
    const auto hp = engine::ReadHp(local);
    int left = hp ? hp->hp : 0;
    if (hp && hp->hp > 0) {
        // Never under the dying line: at exactly 1 the game's "in death" test (health 1, no bleed-out timer) holds, and the
        // escape it starts ends in die_common (Discord "Anchor Enemy No Escape": 294 -> 1, dead 0.8 s later, no hit).
        left = rm::GrabMash::HealthAfter(hp->hp, hp->max, cfg.hurt, re5::off::kPlayerDownAtHp);
        SafeStore<std::int16_t>(local + re5::off::kHp, static_cast<std::int16_t>(left));
        if (!online) {  // online the host's session sees each player's health drop and counts it as a hit
            rm::DamageEvent damage;  // as PlayerHit tells the run of the game's own
            damage.now = now;
            damage.amount = hp->hp - left;
            damage.hp_before = hp->hp;
            damage.hp_after = left;
            damage.hp_max = hp->max;
            g->run->OnPlayerDamaged(damage);
        }
    }
    RM_LOGI("anchor grab: %s %d out after %.1f s (%d presses): %s thrown off (%s), hp %d -> %d of %d",
            online ? (g->onlineWave.isHost ? "online, the host's player" : "online, the guest's player") : "player", seat + 1,
            now - s.since, s.mash.Had(), cls.c_str(), reaction.c_str(), hp ? hp->hp : -1, left, hp ? hp->max : -1);
}

// "BREAK FREE", the button (the pad's A, the keyboard's F, or both: whatever this player may hold) and how far the presses
// have come, low in the view of the player it holds.
void DrawAnchorGrabIn(float x0, float y0, float width, float height, const rm::GrabMash& mash, bool pad, bool key, double now) {
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const float px = arenalook::DisplayScale() * arenatags::TextScale(HudTextSize());
    const float titlePx = 1.5f * arenatags::kTagTitle * px, slant = arenatags::kTagSlant * px;
    const float padX = 2.0f * arenatags::kTagPadX * px, padY = 2.0f * arenatags::kTagPadY * px, gap = 2.0f * arenatags::kBarGap * px;
    ImFont* font = arenalook::Display(titlePx);
    const char* title = "BREAK FREE";
    const float button = 1.7f * titlePx, barW = 2.0f * arenatags::kBarWidth * px, barH = arenatags::kBarHeight * px;
    const float words = arenalook::Width(font, titlePx, title);
    const float row = words + (pad ? gap + button : 0.0f) + (key ? gap + button : 0.0f);
    const float slabW = std::max(row, barW) + 2.0f * padX + slant;
    const float slabH = padY + button + gap + barH + padY;
    const float cx = x0 + width * 0.5f, top = y0 + height * 0.68f;
    const arenatags::Box slab{cx - slabW * 0.5f, top, cx + slabW * 0.5f, top + slabH};
    arenalook::Slab(list, slab, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, slab, arenalook::kRed, slant, std::max(1.0f, 1.5f * px));
    const float left = cx - row * 0.5f, mid = top + padY + button * 0.5f;
    const arenatags::Box titleBox{left, mid - titlePx * 0.5f, left + words, mid + titlePx * 0.5f};
    arenalook::CentredIn(list, font, titlePx, titleBox, arenalook::kPaper, title);
    // The button goes in and out, eight times a second: press it again and again.
    const float size = button * (static_cast<int>(now * 8.0) % 2 == 0 ? 1.0f : 0.82f);
    ImVec2 at(left + words + gap + (button - size) * 0.5f, mid - size * 0.5f);
    if (pad) {
        DrawPadButton(list, font, at, size, "A");
        at.x += gap + button;
    }
    if (key) {
        const arenatags::Box cap{at.x, at.y, at.x + size, at.y + size};
        arenalook::SlabFrame(list, cap, arenalook::kGold, 0.0f, std::max(1.0f, 1.5f * px));
        arenalook::CentredIn(list, font, titlePx * size / button, cap, arenalook::kGold, "F");
    }
    const arenatags::Box bar{cx - barW * 0.5f, top + padY + button + gap, cx + barW * 0.5f, top + padY + button + gap + barH};
    arenalook::Bar(list, bar, static_cast<float>(mash.Share()), arenalook::kGold);
}
