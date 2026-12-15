// ---- A yard's edge (rm/yard_watch.h; the New Maps and Arenas workshop, 2026-12-15, "edge") -------------------------------
// One fight's yard of a long campaign area (maps.json "area") is an arena of its own, and the rest of the area is still
// there. A player who leaves it sees "LEAVING THE YARD / BACK IN 3" with a bar; turning round ends it, else they are put back
// where they last stood inside. Solo and split screen: each player's own. Online: each PC watches its own player alone (the
// partner's copy follows over the network, as with the start: MoveOnlineToCampaignStart), so nothing is sent.
// Included by mod.cpp after signal_flare_drive.inc; drawn by DrawYardEdge.

struct YardEdgeSeat {
    rm::YardWatch watch;
    double busy = 0.0;    // the count over with the player held in something: for how long (the fight's seconds)
    int left = 0;         // times they left it, and were put back, this arena
    int back = 0;
};
struct YardEdge {
    std::uint64_t key = ~0ull;  // the arena it is for; ~0: none
    int map = -1;
    double lastAt = -1.0;  // the last look (-1 after a pause)
    std::array<YardEdgeSeat, 2> seats;
};
YardEdge g_yard;
// The count over while the player is grabbed, hurt, climbing or in a move of their own: it ends first, for this long at most.
constexpr double kYardBusySeconds = 2.0;

// The yard being fought in on this PC (nullptr: none), and whether it is an online one.
const rm::MapDef* YardFoughtIn(bool& online) {
    online = OnlineArenaOwnsMatch();
    if (!g->match.inMatch) return nullptr;
    const rm::MapDef* map = nullptr;
    if (online) {
        if (g->onlineWave.displayPhase == 1) map = OnlineCampaignMap();
    } else if (!IsOnlineMercenaries() && g->run->HasActiveRun() && g->run->phase() == rm::Phase::ArenaActive) {
        map = CurrentMap();
    }
    return map != nullptr && map->area && map->start ? map : nullptr;
}

// Where a player who never stood in the yard is put: their own start (the map editor's, while it is in the yard).
std::array<double, 3> YardStart(const rm::MapDef& map, int seat, bool online) {
    const MapStarts s = online ? MapStarts{map.start, map.start2} : StartsOf(map);
    const bool two = online ? autopilot::OnlineEntryRole() == 1 : seat == 1;
    const auto& at = two && s.start2 ? s.start2 : s.start;
    return at && map.area->Holds((*at)[0], (*at)[1], (*at)[2]) ? *at : *map.start;
}

void LogYard(const char* why) {
    for (std::size_t i = 0; i < g_yard.seats.size(); ++i) {
        const YardEdgeSeat& s = g_yard.seats[i];
        if (s.left > 0) RM_LOGI("yard: map %d %s: player %zu left it %d time(s), put back %d", g_yard.map, why, i + 1, s.left, s.back);
    }
}

void DriveYardEdge(double now) {
    bool online = false;
    const rm::MapDef* map = YardFoughtIn(online);
    const int arena = map == nullptr ? 0 : online ? g->onlineWave.arenaNumber : g->run->state().arena_index;
    const std::uint64_t key = map ? (static_cast<std::uint64_t>(g->matchGeneration) << 8) | static_cast<std::uint64_t>(arena & 0xFF) : ~0ull;
    if (key != g_yard.key) {
        LogYard("is over");
        g_yard = {};
        g_yard.key = key;
        if (map) {
            g_yard.map = map->stage;
            RM_LOGI("yard: map %d (%s) on stage %d: x %.0f to %.0f, y %.0f to %.0f, z %.0f to %.0f%s", map->stage, map->id.c_str(),
                    map->LoadedStage(), map->area->min[0], map->area->max[0], map->area->min[1], map->area->max[1], map->area->min[2],
                    map->area->max[2], online ? " (online: this PC's player)" : "");
        }
    }
    if (map == nullptr) return;
    if (mapeditor::Open() || mapeditor::HoldWaves()) {  // surveying: its spots can be out there
        for (YardEdgeSeat& s : g_yard.seats) s.watch.Rest();
        return;
    }
    if (GamePaused()) {
        g_yard.lastAt = -1.0;
        return;
    }
    const double dt = g_yard.lastAt < 0.0 ? 0.0 : std::clamp(now - g_yard.lastAt, 0.0, 0.25);
    g_yard.lastAt = now;
    const int seats = online ? 1 : std::clamp(g->run->SeatCount(), 1, 2);
    for (int seat = 0; seat < seats; ++seat) {
        YardEdgeSeat& s = g_yard.seats[static_cast<std::size_t>(seat)];
        const std::uintptr_t unit = online ? engine::LocalPlayer() : engine::HumanPlayerInSlot(seat);
        const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
        if (!hp || hp->hp <= 0) {  // dead or not there; a player on the ground is watched (their partner has to reach them)
            s.watch.Rest();
            s.busy = 0.0;
            continue;
        }
        float p[3];
        UnitPosition(unit, p);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]) || (p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f)) continue;
        const std::string action = engine::CurrentActionName(unit);
        const bool free = ActionAllowsSpecial(action);
        const bool was = s.watch.Outside();
        s.watch.Look(*map->area, {p[0], p[1], p[2]}, free, dt);
        if (s.watch.Outside() && !was && ++s.left <= 12) {
            RM_LOGI("yard: player %d leaves %s at %.0f %.0f %.0f (%s)", seat + 1, map->id.c_str(), p[0], p[1], p[2], action.c_str());
        }
        if (!s.watch.Due()) {
            s.busy = 0.0;
            continue;
        }
        if (!free && s.busy < kYardBusySeconds) {
            s.busy += dt;
            continue;
        }
        const auto to = s.watch.Back(YardStart(*map, seat, online));
        const float dest[3] = {static_cast<float>(to[0]), static_cast<float>(to[1]), static_cast<float>(to[2])};
        // Held in a drop outside: waiting again first, as DriveJumpDown lets them go.
        if (JumpDownAction(action)) (void)engine::StartAction(unit, 0, "cPlAction_pl_act_wait");
        const int copies = engine::WarpUnit(unit, dest);
        if (copies == 0) continue;  // not movable just now: the next tick
        ++s.back;
        s.busy = 0.0;
        s.watch.Rest();
        RM_LOGI("yard: player %d put back in %s: from %.0f %.0f %.0f (%s) to %.0f %.0f %.0f (%d copies)", seat + 1, map->id.c_str(), p[0],
                p[1], p[2], action.c_str(), dest[0], dest[1], dest[2], copies);
    }
}

// "LEAVING THE YARD", the count and its bar, in the view of the player it is for (as the supply crate's take).
void DrawYardEdgeIn(float x0, float y0, float width, float height, const rm::YardWatch& watch) {
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const float px = arenalook::DisplayScale() * arenatags::TextScale(matchui::MenuTextSize());
    const float titlePx = arenatags::kTagTitle * px, countPx = 2.0f * arenatags::kTagTitle * px, slant = arenatags::kTagSlant * px;
    const float padX = 2.0f * arenatags::kTagPadX * px, padY = 2.0f * arenatags::kTagPadY * px, gap = 2.0f * arenatags::kBarGap * px;
    ImFont* titleFont = arenalook::Display(titlePx);
    ImFont* countFont = arenalook::Display(countPx);
    const char* title = "LEAVING THE YARD";
    const std::string count = "BACK IN " + std::to_string(watch.Count());
    const float barW = 2.0f * arenatags::kBarWidth * px, barH = arenatags::kBarHeight * px;
    const float words = std::max(arenalook::Width(titleFont, titlePx, title), arenalook::Width(countFont, countPx, count.c_str()));
    const float slabW = std::max(words, barW) + 2.0f * padX + slant;
    const float slabH = padY + titlePx + gap + countPx + gap + barH + padY;
    const float cx = x0 + width * 0.5f, top = y0 + height * 0.28f;  // under the enemies left
    const arenatags::Box slab{cx - slabW * 0.5f, top, cx + slabW * 0.5f, top + slabH};
    arenalook::Slab(list, slab, arenalook::kPanel, slant);
    arenalook::SlabFrame(list, slab, arenalook::kRed, slant, std::max(1.0f, 1.5f * px));
    const arenatags::Box titleBox{slab.left, top + padY, slab.right, top + padY + titlePx};
    arenalook::CentredIn(list, titleFont, titlePx, titleBox, arenalook::kPaper, title);
    const arenatags::Box countBox{slab.left, titleBox.bottom + gap, slab.right, titleBox.bottom + gap + countPx};
    arenalook::CentredIn(list, countFont, countPx, countBox, arenalook::kRed, count.c_str());
    const arenatags::Box bar{cx - barW * 0.5f, countBox.bottom + gap, cx + barW * 0.5f, countBox.bottom + gap + barH};
    arenalook::Bar(list, bar, static_cast<float>(watch.Left()), arenalook::kRed);
}

void DrawYardEdge() {
    if (g_yard.key == ~0ull || !g->match.inMatch) return;
    if (std::none_of(g_yard.seats.begin(), g_yard.seats.end(), [](const YardEdgeSeat& s) { return s.watch.Outside(); })) return;
    const auto views = engine::ReadCameraViews();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    for (const engine::CameraView& cam : views) {
        const bool region = cam.region[2] > cam.region[0] && cam.region[3] > cam.region[1];
        if (views.size() > 1 && !region) continue;
        const float x0 = region ? static_cast<float>(cam.region[0]) : 0.0f;
        const float y0 = region ? static_cast<float>(cam.region[1]) : 0.0f;
        const float w = region ? static_cast<float>(cam.region[2] - cam.region[0]) : display.x;
        const float h = region ? static_cast<float>(cam.region[3] - cam.region[1]) : display.y;
        // A split screen's views are the players in their order on screen, as DrawSupplyCrates has them.
        std::size_t seat = 0;
        if (views.size() > 1) {
            for (const engine::CameraView& other : views) {
                if (&other == &cam || !(other.region[2] > other.region[0] && other.region[3] > other.region[1])) continue;
                if (other.region[1] < cam.region[1] || (other.region[1] == cam.region[1] && other.region[0] < cam.region[0])) ++seat;
            }
        }
        if (seat >= g_yard.seats.size() || !g_yard.seats[seat].watch.Outside()) continue;
        list->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), true);
        DrawYardEdgeIn(x0, y0, w, h, g_yard.seats[seat].watch);
        list->PopClipRect();
    }
}
