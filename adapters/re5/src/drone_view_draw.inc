// Drone view's screen (desk drone-view; drone_view_drive.inc has the camera, the input and the pings): the downed player's strip
// (WATCHING <NAME>, the enemies left and their health at the bottom left, the buttons at the bottom right, the drone's frame)
// and the marks (the downed player's own ping, the partner from the drone; the partner's ping on the standing PC). Included
// after DrawPointMarkersIn, outside the file's unnamed namespace (DrawUnguarded calls DrawDroneView).
// ---- the screen ------------------------------------------------------------------------------------------------------------
namespace {

// A button's chip: the pad's in its Xbox colour, a key's in paper.
ImU32 DroneChipColour(const std::string& button, bool pad) {
    if (!pad) return arenalook::kPaper;
    if (button == "A") return IM_COL32(96, 184, 60, 255);
    if (button == "B") return IM_COL32(214, 64, 48, 255);
    if (button == "X") return IM_COL32(64, 128, 224, 255);
    if (button == "Y") return IM_COL32(236, 190, 40, 255);
    return IM_COL32(86, 72, 60, 255);
}

// The keyboard's names for the hints: the KEYS tab's, and RE5's own four movement keys ("WASD" when each is one letter).
dv::KeyNames DroneKeyNames() {
    using rm::keybinds::Bind;
    const rm::keybinds::Keys keys = KeysOf(g->settings);
    const auto name = [&](Bind b) { return KeyName(keys.key[static_cast<std::size_t>(b)]); };
    dv::KeyNames k;
    k.switchKey = name(Bind::DroneSwitch);
    k.ping = name(Bind::DronePing);
    k.up = name(Bind::DroneUp);
    k.down = name(Bind::DroneDown);
    k.fast = name(Bind::DroneFast);
    std::string move;
    for (const int code : {g_drone.moveKeys[0], g_drone.moveKeys[2], g_drone.moveKeys[1], g_drone.moveKeys[3]}) {
        const std::string n = KeyName(code);
        if (n.size() != 1) {
            move = "MOVE KEYS";
            break;
        }
        move += n;
    }
    k.move = move;
    return k;
}

// The flight modes' keys too (DRONE MODE, FLIP, HORN, and RE5's move keys as tip and turn: "WS", "AD").
df::KeyNames DroneFlyKeyNames() {
    using rm::keybinds::Bind;
    const rm::keybinds::Keys keys = KeysOf(g->settings);
    const auto name = [&](Bind b) { return KeyName(keys.key[static_cast<std::size_t>(b)]); };
    const auto pair = [](int a, int b, const char* other) {
        const std::string x = KeyName(a), y = KeyName(b);
        return x.size() == 1 && y.size() == 1 ? x + y : std::string(other);
    };
    df::KeyNames k;
    k.base = DroneKeyNames();
    k.mode = name(Bind::DroneMode);
    k.flip = name(Bind::DroneFlip);
    k.horn = name(Bind::DroneHorn);
    k.tip = pair(g_drone.moveKeys[0], g_drone.moveKeys[1], "MOVE KEYS");
    k.turn = pair(g_drone.moveKeys[2], g_drone.moveKeys[3], "TURN KEYS");
    return k;
}

// The bottom left: WATCHING <NAME>, the enemies left (or the boss's share), their health.
void DrawDroneCard(const HudCanvas& c, float px) {
    ImDrawList* list = c.list;
    const float titlePx = arenatags::kTagTitle * px, smallPx = arenatags::kTagSmall * px, slant = arenatags::kTagSlant * px;
    const float padX = arenatags::kTagPadX * px, padY = arenatags::kTagPadY * px, gap = arenatags::kBarGap * px;
    ImFont* title = arenalook::Display(titlePx);
    ImFont* body = arenalook::Body(smallPx);
    const std::string watching = "WATCHING " + (g_drone.partnerName.empty() ? std::string("PARTNER") : g_drone.partnerName);
    const auto& wave = g->onlineWave;
    std::string line;
    if (wave.displayPhase == 2) line = "ARENA CLEARED";
    else if (const auto boss = OnlineBossTop()) line = std::to_string(boss->percent) + " PERCENT " + boss->name;
    else line = std::to_string(std::max(0, wave.displayRemaining)) + (wave.displayRemaining == 1 ? " ENEMY LEFT" : " ENEMIES LEFT");
    float share = 0.0f;
    bool hp = false;
    if (g_drone.partner) {
        if (const auto h = engine::ReadHp(g_drone.partner); h && h->max > 0) {
            share = std::clamp(static_cast<float>(h->hp) / static_cast<float>(h->max), 0.0f, 1.0f);
            hp = true;
        }
    }
    const float barW = 2.0f * arenatags::kBarWidth * px, barH = arenatags::kBarHeight * px;
    const float w = std::max({arenalook::Width(title, titlePx, watching.c_str()), arenalook::Width(body, smallPx, line.c_str()), barW}) + 2.0f * padX + slant;
    const float h = padY + titlePx + gap + smallPx + (hp ? gap + barH : 0.0f) + 2.0f * padY;
    const float left = c.ox + 46.0f * c.base, bottom = c.oy + (720.0f - 48.0f) * c.base;  // the skill rings' place (hidden meanwhile)
    const arenatags::Box slab{left, bottom - h, left + w, bottom};
    arenalook::Slab(list, slab, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, slab, arenalook::kGold, slant, std::max(1.0f, 1.5f * px));
    const float x = left + padX + slant * 0.5f;
    float y = slab.top + padY;
    list->AddText(title, titlePx, ImVec2(x, y), arenalook::kGold, watching.c_str());
    y += titlePx + gap;
    list->AddText(body, smallPx, ImVec2(x, y), arenalook::kPaper, line.c_str());
    y += smallPx + gap;
    if (hp) {
        const ImU32 colour = share > 0.5f ? IM_COL32(166, 212, 111, 255) : share > 0.25f ? arenalook::kGold : kDronePingRed;
        arenalook::Bar(list, arenatags::Box{x, y, x + barW, y + barH}, share, colour);
    }
}

// The bottom right: the buttons, in rows of four from the bottom up, over the health ring and what shares its corner.
void DrawDroneHints(const HudCanvas& c, float px) {
    const bool pad = g_drone.padAt >= g_drone.keysAt;
    const std::vector<dv::Hint> hints = g_drone.view.mode() == dv::Mode::Drone
                                            ? df::Hints(g_fly.flight, pad, DronePadLayout(), DroneFlyKeyNames(), g_drone.partner != 0)
                                            : dv::Hints(g_drone.view.mode(), pad, DroneKeyNames(), g_drone.partner != 0);
    if (hints.empty()) return;
    ImDrawList* list = c.list;
    const float smallPx = arenatags::kTagSmall * px, padX = arenatags::kTagPadX * px, padY = arenatags::kTagPadY * px;
    const float slant = arenatags::kTagSlant * px, space = 10.0f * px, rowGap = 6.0f * px;
    ImFont* body = arenalook::Body(smallPx);
    const float chipH = smallPx + 2.0f * padY;
    const float right = c.ox + (1280.0f - 30.0f) * c.base;
    const float over = g_ownHudTop[0] > 0.0f ? g_ownHudTop[0] + 8.0f : 160.0f;  // the own HUD's corner, else the game's ring
    float bottom = c.oy + (720.0f - over) * c.base;
    constexpr std::size_t kPerRow = 4;
    const std::size_t rows = (hints.size() + kPerRow - 1) / kPerRow;
    for (std::size_t row = rows; row-- > 0;) {
        const std::size_t first = row * kPerRow, last = std::min(hints.size(), first + kPerRow);
        // Measure the row, then lay it out from the right edge leftward.
        float width = 0.0f;
        for (std::size_t i = first; i < last; ++i) {
            width += arenalook::Width(body, smallPx, hints[i].button.c_str()) + 2.0f * padX + slant + 4.0f * px +
                     arenalook::Width(body, smallPx, hints[i].label.c_str()) + (i + 1 < last ? space : 0.0f);
        }
        float x = right - width;
        const float top = bottom - chipH;
        for (std::size_t i = first; i < last; ++i) {
            const dv::Hint& hnt = hints[i];
            const float bw = arenalook::Width(body, smallPx, hnt.button.c_str()) + 2.0f * padX + slant;
            const arenatags::Box chip{x, top, x + bw, top + chipH};
            arenalook::Slab(list, chip, DroneChipColour(hnt.button, pad), slant);
            arenalook::CentredIn(list, body, smallPx, chip, arenalook::kInk, hnt.button.c_str());
            x += bw + 4.0f * px;
            const ImVec2 at(x, top + padY);
            arenalook::Text(list, body, smallPx, at, arenalook::kPaper, hnt.label.c_str());
            x += arenalook::Width(body, smallPx, hnt.label.c_str()) + space;
        }
        bottom = top - rowGap;
    }
}

// A line in a slab at the middle of the screen across, its top at `top` (pixels); its height back.
float DroneCentredSlab(const HudCanvas& c, float px, float top, const std::string& text, ImU32 colour, ImU32 frame, float size = 1.0f) {
    ImDrawList* list = c.list;
    const float textPx = arenatags::kTagTitle * px * size, padX = arenatags::kTagPadX * px, padY = arenatags::kTagPadY * px;
    const float slant = arenatags::kTagSlant * px;
    ImFont* font = arenalook::Display(textPx);
    const float w = arenalook::Width(font, textPx, text.c_str()) + 2.0f * padX + slant, h = textPx + 2.0f * padY;
    const float cx = ImGui::GetIO().DisplaySize.x * 0.5f;
    const arenatags::Box box{cx - w * 0.5f, top, cx + w * 0.5f, top + h};
    arenalook::Slab(list, box, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, box, frame, slant, std::max(1.0f, 1.5f * px));
    arenalook::CentredIn(list, font, textPx, box, colour, text.c_str());
    (void)c;
    return h;
}

// The FPV screen (the workshop's "osd": "Speed, height, a throttle bar and the mode in the corners, the way FPV goggles show
// them. It replaces DRONE 12 M UP in the FPV modes"): the mode at the top left, the throttle bar on the left, a small cross
// in the middle, the speed and height at the bottom; CRASHED (BOOM after a blast) and BACK UP IN 2; what the throttle wants;
// the blast's charge at the top right (BOMB READY, or BOMB 23 counting down: desk drone-explodes-on-impact-every-30-s).
void DrawDroneOsd(const HudCanvas& c, float px, double now) {
    ImDrawList* list = c.list;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const df::Fpv& s = g_fly.fpv;
    const float inset = 0.05f * std::min(display.x, display.y);
    const ImU32 paper = IM_COL32(251, 238, 221, 220);
    const float smallPx = arenatags::kTagSmall * px, titlePx = arenatags::kTagTitle * px;
    ImFont* body = arenalook::Body(smallPx);
    ImFont* title = arenalook::Display(titlePx);
    // The mode, top left.
    const char* mode = df::FlightName(g_fly.flight);
    list->AddText(title, titlePx, ImVec2(inset + 2.0f, inset + 2.0f), IM_COL32(0, 0, 0, 170), mode);
    list->AddText(title, titlePx, ImVec2(inset, inset), arenalook::kGold, mode);
    // The blast's charge, top right.
    {
        char bomb[24];
        const bool ready = df::BlastReady(g_fly.flight, g_fly.lastBlast, now, netprobe::GroupSize());
        if (ready && g_fly.blastOff) std::snprintf(bomb, sizeof(bomb), "BOMB OFF");  // a guest whose hits have no way to the host
        else if (ready) std::snprintf(bomb, sizeof(bomb), "BOMB READY");
        else std::snprintf(bomb, sizeof(bomb), "BOMB %d", static_cast<int>(std::ceil(df::BlastLeft(g_fly.lastBlast, now, netprobe::GroupSize()))));
        const float bw = arenalook::Width(title, titlePx, bomb);
        const ImVec2 at(display.x - inset - bw, inset);
        list->AddText(title, titlePx, ImVec2(at.x + 2.0f, at.y + 2.0f), IM_COL32(0, 0, 0, 170), bomb);
        list->AddText(title, titlePx, at, ready && !g_fly.blastOff ? kDronePingRed : paper, bomb);
    }
    // The throttle bar, left middle, filling up from the bottom.
    const float barW = 12.0f * px, barH = 0.32f * display.y, left = inset, bottom = display.y * 0.5f + barH * 0.5f;
    const float share = std::clamp(s.throttle, 0.0f, 1.0f);
    list->AddRectFilled(ImVec2(left, bottom - barH), ImVec2(left + barW, bottom), IM_COL32(28, 18, 11, 170));
    list->AddRectFilled(ImVec2(left, bottom - barH * share), ImVec2(left + barW, bottom), arenalook::kGold);
    list->AddRect(ImVec2(left, bottom - barH), ImVec2(left + barW, bottom), paper, 0.0f, 0, std::max(1.0f, 1.2f * px));
    if (g_fly.flight == df::Flight::Acro) {  // a third hovers: its mark
        const float y = bottom - barH / 3.0f;
        list->AddLine(ImVec2(left - 4.0f * px, y), ImVec2(left + barW + 4.0f * px, y), paper, std::max(1.0f, 1.2f * px));
    }
    char thr[24];
    std::snprintf(thr, sizeof(thr), "THR %d%%", static_cast<int>(std::lround(share * 100.0f)));
    list->AddText(body, smallPx, ImVec2(left, bottom + 6.0f * px), paper, thr);
    // A small cross in the middle.
    const float cx = display.x * 0.5f, cy = display.y * 0.5f, arm = 9.0f * px, thick = std::max(1.0f, 1.5f * px);
    list->AddLine(ImVec2(cx - arm, cy), ImVec2(cx - arm * 0.35f, cy), paper, thick);
    list->AddLine(ImVec2(cx + arm * 0.35f, cy), ImVec2(cx + arm, cy), paper, thick);
    list->AddLine(ImVec2(cx, cy - arm), ImVec2(cx, cy - arm * 0.35f), paper, thick);
    // The speed and the height, bottom middle.
    char tag[64];
    const float kmh = dv::Length(s.v) * 0.036f;
    if (s.floorSeen) std::snprintf(tag, sizeof(tag), "%.0f KM/H   %.1f M", kmh, std::max(0.0f, s.at[1] - s.floorY) / 100.0f);
    else std::snprintf(tag, sizeof(tag), "%.0f KM/H", kmh);
    const float padX = arenatags::kTagPadX * px, padY = arenatags::kTagPadY * px, slant = arenatags::kTagSlant * px;
    const float w = arenalook::Width(body, smallPx, tag) + 2.0f * padX + slant, h = smallPx + 2.0f * padY;
    const float tagBottom = c.oy + (720.0f - 30.0f) * c.base;
    const arenatags::Box box{cx - w * 0.5f, tagBottom - h, cx + w * 0.5f, tagBottom};
    arenalook::Slab(list, box, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, box, paper, slant, std::max(1.0f, 1.2f * px));
    arenalook::CentredIn(list, body, smallPx, box, arenalook::kPaper, tag);
    // What the moment says, a little under the middle.
    const float sayTop = display.y * 0.62f;
    if (s.phase == df::Phase::Crashed) {
        const double left2 = df::CrashLeft(s, now);  // 2 s once it is down (still falling: 2)
        const float h1 = DroneCentredSlab(c, px, display.y * 0.40f, g_fly.blastCrash ? "BOOM" : "CRASHED", kDronePingRed, kDronePingRed, 1.6f);
        char back[32];
        std::snprintf(back, sizeof(back), "BACK UP IN %d", static_cast<int>(std::ceil(left2)));
        DroneCentredSlab(c, px, display.y * 0.40f + h1 + 6.0f * px, back, arenalook::kPaper, paper);
        return;
    }
    const bool pad = g_drone.padAt >= g_drone.keysAt;
    const std::string throttleButton = pad ? (DronePadLayout() == df::PadLayout::Radio ? "LS UP" : "RT") : DroneKeyNames().up;
    if (!s.released && g_fly.sticks.throttle >= df::kReleaseThrottle) {
        DroneCentredSlab(c, px, sayTop, "LET GO OF THE THROTTLE: IT STARTS AT 0", arenalook::kPaper, arenalook::kGold, 0.8f);
    } else if (s.phase == df::Phase::Waiting) {
        DroneCentredSlab(c, px, sayTop, throttleButton + ": THE THROTTLE TO TAKE OFF", arenalook::kPaper, arenalook::kGold, 0.8f);
    }
}

// The drone's frame: its four corners and DRONE   12 M UP at the bottom middle.
void DrawDroneFrame(const HudCanvas& c, float px) {
    ImDrawList* list = c.list;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float inset = 0.05f * std::min(display.x, display.y), arm = 0.06f * std::min(display.x, display.y);
    const float thick = std::max(2.0f, 3.0f * px);
    const ImU32 colour = IM_COL32(251, 238, 221, 170);
    const float l = inset, r = display.x - inset, t = inset, b = display.y - inset;
    for (const auto& [x, y, sx, sy] : {std::array<float, 4>{l, t, 1.0f, 1.0f}, std::array<float, 4>{r, t, -1.0f, 1.0f},
                                       std::array<float, 4>{l, b, 1.0f, -1.0f}, std::array<float, 4>{r, b, -1.0f, -1.0f}}) {
        list->AddLine(ImVec2(x, y), ImVec2(x + sx * arm, y), colour, thick);
        list->AddLine(ImVec2(x, y), ImVec2(x, y + sy * arm), colour, thick);
    }
    char tag[48];
    if (g_drone.floorSeen) std::snprintf(tag, sizeof(tag), "DRONE   %.0f M UP", std::max(0.0f, g_drone.eye[1] - g_drone.floorY) / 100.0f);
    else std::snprintf(tag, sizeof(tag), "DRONE");
    const float smallPx = arenatags::kTagSmall * px, padX = arenatags::kTagPadX * px, padY = arenatags::kTagPadY * px;
    const float slant = arenatags::kTagSlant * px;
    ImFont* body = arenalook::Body(smallPx);
    const float w = arenalook::Width(body, smallPx, tag) + 2.0f * padX + slant, h = smallPx + 2.0f * padY;
    const float cx = display.x * 0.5f, bottom = c.oy + (720.0f - 30.0f) * c.base;
    const arenatags::Box box{cx - w * 0.5f, bottom - h, cx + w * 0.5f, bottom};
    arenalook::Slab(list, box, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, box, colour, slant, std::max(1.0f, 1.2f * px));
    arenalook::CentredIn(list, body, smallPx, box, arenalook::kPaper, tag);
}

}  // namespace

// The drone's notes at the top middle on both PCs: the horn's BZZZT! and the stats' line at the clear.
void DrawDroneNotes(double now) {
    const bool horn = now - g_fly.partnerHornAt < kDroneHornShown || now - g_fly.hornAt < kDroneHornShown;
    const bool stats = !g_fly.statsLines.empty() && now - g_fly.statsAt < kDroneStatsShown;
    if (!horn && !stats) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    const float px = arenalook::DisplayScale() * arenatags::TextScale(HudTextSize());
    float top = c.oy + 120.0f * c.base;
    if (horn) top += DroneCentredSlab(c, px, top, "BZZZT!", arenalook::kGold, arenalook::kGold, 1.3f) + 8.0f * px;
    if (stats) {
        for (const std::string& line : g_fly.statsLines) top += DroneCentredSlab(c, px, top, line, arenalook::kPaper, arenalook::kGold, 0.8f) + 6.0f * px;
    }
}

// Each frame with the run mutex (DrawUnguarded): the downed player's strip and marks; the partner's ping on the standing PC.
void DrawDroneView(double now) {
    if (!g->match.inMatch || !OnlineArenaOwnsMatch() || matchui::IsOpen() || matchui::PauseMenuOpen() || mapeditor::Open()) return;
    const bool on = DroneViewOn();
    const std::uint64_t epoch = g_onlineStageStartup ? g_onlineStageStartup->epoch : 0;
    const bool heard = g_drone.heard.Visible(epoch, now);
    const bool mine = epoch && g_drone.sent.epoch == epoch && dv::PingShown(g_drone.sentAt, now);
    if (epoch && g_fly.epoch == epoch) DrawDroneNotes(now);
    if (!on && !heard && !mine) return;
    const auto views = engine::ReadCameraViews();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (!views.empty()) {
        const engine::CameraView& cam = views.front();
        std::vector<PointMarker> marks;
        float from[3] = {cam.eye[0], cam.eye[1], cam.eye[2]};
        if (mine) marks.push_back({{g_drone.sentMark[0], g_drone.sentMark[1] + 80.0f, g_drone.sentMark[2]}, kDronePingRed, "PINGED "});
        if (on) {
            if (g_drone.view.mode() == dv::Mode::Drone && g_drone.partner) {  // the partner's place from up there
                const dv::Vec3 at = DroneUnitAt(g_drone.partner);
                static std::string label;
                label = (g_drone.partnerName.empty() ? std::string("PARTNER") : g_drone.partnerName) + " ";
                marks.push_back({{at[0], at[1] + 200.0f, at[2]}, kPartnerSupplyBlue, label.c_str()});
            }
        } else if (const auto player = engine::LocalPlayer()) UnitPosition(player, from);
        if (heard) {
            static constexpr const char* labels[] = {"P1 ", "P2 ", "P3 ", "P4 "};
            for (std::size_t seat = 0; seat < g_drone.heard.marks.size(); ++seat) {
                const auto& mark = g_drone.heard.marks[seat];
                if (!dv::PingShown(mark.since, now)) continue;
                marks.push_back({{mark.at[0], mark.at[1] + 80.0f, mark.at[2]}, kDronePingRed,
                                 netprobe::GroupSize() > 2 ? labels[seat] : ""});
            }
        }
        if (!marks.empty()) DrawPointMarkersIn(cam, 0.0f, 0.0f, display.x, display.y, marks, from);
    }
    if (!on) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    const float px = arenalook::DisplayScale() * arenatags::TextScale(HudTextSize());
    if (g_drone.view.mode() == dv::Mode::Drone && df::IsFpv(g_fly.flight)) DrawDroneOsd(c, px, now);
    else if (g_drone.view.mode() == dv::Mode::Drone) DrawDroneFrame(c, px);
    DrawDroneCard(c, px);
    DrawDroneHints(c, px);
}
