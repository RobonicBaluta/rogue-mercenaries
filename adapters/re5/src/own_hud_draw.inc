// The mod's own fight HUD (own_hud.h; the Custom UI workshop, 2026-12-20, https://claude.ai/artifact/2J4DeWw6kPhs3RLnXXD1K6:
// "Everything you read in a fight", "A number and a tag", "Our own ring", Kijuju Heat): your health ring where the game's is,
// with the gun in your hands and its rounds, your name and the number on a tag, the perks at work beside it; your partner's
// health above; the enemies left at the top. What the rings say is the game's own reading (cockpit_hud.h), in solo, split
// screen and online alike, and they go whenever the game shows none (a cutscene, a pause, Photo Mode). Included by mod.cpp
// after hud_modules.inc.

// What the top of the screen counts (UpdateMatchStatus, the game's tick): "12" ENEMIES LEFT, a boss's "87%" and its name, a
// timed fight's seconds, with the run's notice under it. Only with the mod's counter on; else the game's digits show it.
struct TopCount {
    std::string number, label, notice;
    bool hurry = false;    // a clock's last ten seconds
    bool enemies = false;  // the number counts enemies (not a boss's percent or a clock): it knocks down on a kill
};
TopCount g_topCount;

// Where the mod's parts reach this frame, in 1280x720 units, for what shares their corner: each half's from its bottom edge
// (the first one view's), the counter from the top. 0: not drawn.
std::array<float, 2> g_ownHudTop{};
float g_ownCounterBottom = 0.0f;
// The mod's own ring in one view this frame: its left edge and its middle's height (what is placed beside the ring follows it).
std::optional<hudlayout::Point> g_ownRingAt;
// When the overlay last had a frame the ring can be drawn on (GetTickCount; 0 never). The game's tick keeps the game's ring off
// only while there are such frames: with none, nothing of ours shows, and the game's has to.
std::atomic<DWORD> g_ownHudFrameAt{0};
constexpr DWORD kOwnHudFramesMs = 1000;
void OwnHudFrameCame() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 0.0f || display.y <= 0.0f) return;  // nothing can be drawn (HudCanvasNow)
    const DWORD frame = GetTickCount();
    g_ownHudFrameAt = frame ? frame : 1;
}
bool OwnHudFrames() {
    const DWORD at = g_ownHudFrameAt.load();
    return at != 0 && GetTickCount() - at < kOwnHudFramesMs;
}

struct OwnHudSeat {
    ownhud::MaxWatch max;
    // The finish's motion (r-motion "subtle"): the numbers as they roll, the blinks, the parts on their way in.
    ownhud::Roller hp, partnerHp;
    ownhud::ChangeWatch change, partnerChange;
    ownhud::AppearWatch ringIn, partnerIn;
    std::map<std::string, ownhud::AppearWatch> perkIn;  // by the perk's icon and which of those with it
    std::string lastPerks;  // the log's
    double perksToldAt = -100.0;
};
std::array<OwnHudSeat, 2> g_ownHudSeats;
std::array<OwnHudSeat, 4> g_ownHudPartners;

/// The mod draws the fight's HUD itself: MOD SETTINGS' HUD says ROGUE, its ring can be read and hidden, and a run (this PC's or
/// an online one) is being played. The game's own otherwise.
bool OwnHudOn() {
    return ownhud::ClampLook(g->settings.hudLook) == ownhud::kRogue && cockpithud::Installed() && overlay::MenuSurfaceReady() && g->match.inMatch &&
           (g->run->HasActiveRun() || InRogueOnlineMatch());
}
/// The online run being played, by its first arena's epoch (0: none known yet).
std::uint64_t OnlineRunKey() { return g_onlineStageStartup ? g_onlineStageStartup->firstEpoch : 0; }
bool SplitHudNow() { return g->run->HasActiveRun() && g->run->SeatCount() > 1; }
/// ... and its own counter: one view (split screen's strip has the count), with the game's clock and score off as in any run.
bool OwnCounterOn() {
    return OwnHudOn() && g_hudLayout.counter.on && !g->settings.mercHud && engine::Caps().mercHud && !SplitHudNow();
}
/// A card at the top middle stays under the counter.
float UnderCounter(float y) { return g_ownCounterBottom > 0.0f ? std::max(y, g_ownCounterBottom + 6.0f) : y; }

// A part as it is placed in `seat`'s half of a split screen: smaller, from the same corner of that half.
template <class M>
M InHalf(M m, int seat) {
    m.x *= ownhud::kSplitScale;
    m.y *= ownhud::kSplitScale;
    m.scale *= ownhud::kSplitScale;
    const bool bottom = m.anchor == hudlayout::Anchor::BottomLeft || m.anchor == hudlayout::Anchor::BottomCenter ||
                        m.anchor == hudlayout::Anchor::BottomRight;
    if (bottom == (seat == 0)) m.y += kSplitHalfLines;
    return m;
}
template <class M>
M OwnPlace(M m, const HudCanvas& c, bool split, int seat) {
    static_cast<hudlayout::Module&>(m) = hudlayout::OwnScaled(m, c.text);
    return split ? InHalf(m, seat) : pickuphud::Above(m, g_pickupSide, hudlayout::OwnScaled(g_hudLayout.health, c.text));
}

// "1,200 / 1,500" and its small boxed "x1.5" (the u-max pick); their width. `x`, `y`: the number's top left.
float DrawHealthNumber(const HudPen& p, float x, float y, int hp, int max, float size, ImU32 colour) {
    const float from = x;
    const std::string now = ownhud::Points(hp), of = " / " + ownhud::Points(max), tag = ownhud::MaxTag(max);
    const float rest = size * 0.74f;  // (`small` is a Windows macro)
    x += p.Text(p.display, size, x, y, colour, now.c_str());
    x += p.Text(p.value, rest, x, y + size * 0.27f, kHudDim, of.c_str());
    if (!tag.empty()) {
        const float w = HudPen::W(p.value, rest * 0.86f, tag.c_str()) + 8.0f, h = rest * 0.86f + 4.0f;
        x += 6.0f;
        p.Frame(x, y + size * 0.27f, x + w, y + size * 0.27f + h, kHudGold);
        p.Text(p.value, rest * 0.86f, x + 4.0f, y + size * 0.27f + 1.0f, kHudGold, tag.c_str(), 1.0f, false);
        x += w;
    }
    return x - from;
}

// A word on a small slab, its middle at `cx`.
void DrawHudWord(const HudPen& p, const char* word, float size, float cx, float y, ImU32 slab, ImU32 ink) {
    const float w = HudPen::W(p.value, size, word) + 16.0f;
    p.Slab(cx - w * 0.5f, y, cx + w * 0.5f, y + size + 5.0f, slab, 4.0f);
    p.Text(p.value, size, cx - w * 0.5f + 8.0f, y + 2.0f, ink, word, 1.0f, false);
}

// The red a hit leaves on the health until it drains; darker than the health itself once that is red too.
ImU32 TakenColour(const ownhud::Gauge& gauge) { return gauge.low ? IM_COL32(122, 30, 20, 235) : IM_COL32(226, 65, 44, 220); }

const char* RingWord(const cockpithud::Ring& r) { return r.mood == 1 ? "READY" : r.mood == 2 ? "HELP" : nullptr; }

// Health's colour by its condition (r-colour "re": Fine, Caution, Danger); Danger pulses as the old red did.
ImU32 ShadeNow(ownhud::Shade shade, double now) {
    const float pulse = shade == ownhud::kDanger ? 0.8f + 0.2f * static_cast<float>(std::sin(now * 6.0)) : 1.0f;
    return HudFade(hudfinish::ShadeColour(shade), pulse);
}

// The heartbeat line on the tag (q-ecg): from (x, mid), `w` wide, `amp` up and down, in health's colour, a soft shadow under it and
// a bright head at its right.
void DrawHeartbeat(const HudPen& p, float x, float mid, float w, float amp, ownhud::Shade shade, ImU32 colour, double now) {
    if (!p.list) return;
    const std::vector<ownhud::LinePoint> line = ownhud::HeartbeatLine(now, shade);
    std::vector<ImVec2> at, under;
    at.reserve(line.size());
    under.reserve(line.size());
    const float o = std::max(1.0f, p.S(1.2f));
    for (const ownhud::LinePoint& q : line) {
        at.push_back(p.P(x + w * q.x, mid - amp * q.y));
        under.push_back(ImVec2(at.back().x + o, at.back().y + o));
    }
    p.list->AddPolyline(under.data(), static_cast<int>(under.size()), HudFade(IM_COL32(0, 0, 0, 120), p.alpha), 0, std::max(1.0f, p.S(2.0f)));
    p.list->AddPolyline(at.data(), static_cast<int>(at.size()), HudFade(colour, p.alpha), 0, std::max(1.0f, p.S(1.6f)));
    p.list->AddCircleFilled(at.back(), std::max(1.0f, p.S(1.9f)), HudFade(hudfinish::Mix(colour, IM_COL32(255, 255, 255, 255), 0.55f), p.alpha), 10);
}

// A tab on a plate's left (the tag's): health's colour, a dark line along its edge.
void DrawTab(const HudPen& p, float x, float top, float bottom, float width, float slant, ImU32 colour) {
    p.Slab(x, top, x + width, bottom, colour, slant);
    if (!p.list) return;
    // Along its right edge (from (x + width, top) to (x + width - slant, bottom)), 2 in from each end.
    const float k = 2.0f * slant / std::max(1.0f, bottom - top);
    p.list->AddLine(p.P(x + width - k, top + 2.0f), p.P(x + width - slant + k, bottom - 2.0f), HudFade(IM_COL32(0, 0, 0, 115), p.alpha),
                    std::max(1.0f, p.S(1.2f)));
}

float DodgePipShare(std::uintptr_t unit, double now);  // Midnight Wesker's dodge, how ready (wesker_dodge.inc; -1 none)
// `slid`: how far (1280x720 units) the ring is from its place as it slides in; the tag keeps to the screen's edge from its place.
void DrawOwnRing(const HudCanvas& c, const hudlayout::Health& m, const cockpithud::Ring& r, const std::string& name, const std::string& named,
                 const OwnHudSeat& st, float alpha, float slid, double now) {
    IDirect3DDevice9* device = overlay::FrameDevice();
    const ownhud::Gauge gauge = ownhud::GaugeOf(r.hp, r.max, r.lagging, r.downSeconds, r.downTotal);
    const ownhud::Shade shade = gauge.down ? ownhud::kDanger : ownhud::ShadeOf(r.hp, r.max);
    const ImU32 health = ShadeNow(shade, now);
    const int shown = gauge.down ? r.hp : st.hp.Shown(now);  // the number as it rolls (r-motion "subtle")
    const float hit = st.change.Hit(now), heal = st.change.Heal(now);
    DrawHudModule(c, m, alpha, 1.0f, [&](const HudPen& p, ImVec2) {
        constexpr float kMid = ownhud::kRingBox * 0.5f;
        constexpr float kR = 79.0f, kWidth = 12.0f;  // the track's middle and width
        if (p.list) {
            const ImVec2 mid = p.P(kMid, kMid);
            const auto arc = [&](float from, float to, float radius, float width, ImU32 colour) {
                if (to - from < 0.4f) return;
                constexpr float kRad = IM_PI / 180.0f;
                p.list->PathArcTo(mid, p.S(radius), from * kRad, to * kRad, std::max(6, static_cast<int>((to - from) / 4.0f)));
                p.list->PathStroke(HudFade(colour, p.alpha), 0, p.S(width));
            };
            // A line across the track at `degrees`.
            const auto across = [&](float degrees, float from, float to, float width, ImU32 colour) {
                const float a = degrees * IM_PI / 180.0f, x = std::cos(a), y = std::sin(a);
                p.list->AddLine(ImVec2(mid.x + x * p.S(from), mid.y + y * p.S(from)), ImVec2(mid.x + x * p.S(to), mid.y + y * p.S(to)),
                                HudFade(colour, p.alpha), std::max(1.0f, p.S(width)));
            };
            // The disc, lit from above its middle, inside a gold hairline.
            hudfinish::Disc(p.list, mid, p.S(70.0f), HudFade(IM_COL32(58, 38, 20, 222), p.alpha), HudFade(IM_COL32(14, 8, 4, 232), p.alpha), 64);
            p.list->AddCircle(mid, p.S(70.5f), HudFade(IM_COL32(255, 255, 255, 22), p.alpha), 64, std::max(1.0f, p.S(1.0f)));
            p.list->AddCircle(mid, p.S(86.5f), HudFade(IM_COL32(239, 199, 122, 128), p.alpha), 96, std::max(1.0f, p.S(1.2f)));
            // The track, dark with its outer edge lit; what the last hits took, until it drains (above the health the game reads:
            // a heal's roll up is not red).
            const float fill = ownhud::Degrees(gauge.down ? gauge.fill : ownhud::Share(shown, r.max));
            const float chip = std::max(fill, ownhud::Degrees(gauge.chip));
            arc(0.0f, ownhud::kLap, kR, kWidth, IM_COL32(0, 0, 0, 150));
            arc(0.0f, ownhud::kLap, kR + kWidth * 0.5f - 1.5f, 1.2f, IM_COL32(255, 255, 255, 26));
            arc(std::max(fill, ownhud::Degrees(gauge.fill)), chip, kR, kWidth, TakenColour(gauge));
            if (fill >= 0.4f) {
                // The glow under the health (brighter as it comes back), the health, its lit inner edge.
                arc(0.0f, fill, kR, kWidth + 7.0f, hudfinish::Faded(health, 0.12f + 0.3f * heal));
                arc(0.0f, fill, kR, kWidth + 3.0f, hudfinish::Faded(health, 0.24f + 0.3f * heal));
                arc(0.0f, fill, kR, kWidth, health);
                arc(0.0f, fill, kR - kWidth * 0.5f + 1.6f, 1.4f, IM_COL32(255, 255, 255, 90));
            }
            // A blink: white as a hit lands, green as health comes back.
            if (hit > 0.0f) arc(0.0f, chip, kR, kWidth + 1.0f, hudfinish::Faded(IM_COL32(255, 255, 255, 255), 0.85f * hit));
            if (heal > 0.0f) arc(0.0f, fill, kR, kWidth + 1.0f, hudfinish::Faded(IM_COL32(234, 255, 217, 255), 0.7f * heal));
            // Where it ends, then a notch every tenth of the lap, the half bolder (r-ring "ticks").
            if (fill >= 0.4f && fill < ownhud::kLap - 0.5f) across(fill, kR - kWidth * 0.5f - 2.0f, kR + kWidth * 0.5f + 2.0f, 2.0f, IM_COL32(255, 246, 230, 255));
            for (int k = 1; k < ownhud::kNotches; ++k) {
                across(ownhud::NotchDegrees(k), kR - kWidth * 0.5f - 1.0f, kR + kWidth * 0.5f + 1.0f, ownhud::BoldNotch(k) ? 2.6f : 1.7f,
                       IM_COL32(14, 8, 4, 230));
            }
            // The gatling's and the laser's heat, inside the health.
            if (r.heatOn && !gauge.down) {
                arc(0.0f, ownhud::kLap, 67.0f, 5.0f, IM_COL32(0, 0, 0, 120));
                arc(0.0f, ownhud::Degrees(static_cast<float>(r.heat)), 67.0f, 5.0f, r.overheated ? kHudRed : kHudAccent);
            }
            // Midnight Wesker's dodge (the Wesker and Uroboros Wesker workshop, wesker_dodge.inc): a pip in the ring's gap, gold
            // and full when ready, else a dark one filling round as it comes back.
            if (const float dodge = DodgePipShare(r.unit, now); dodge >= 0.0f && !gauge.down) {
                constexpr float kPipAt = 315.0f, kPip = 8.0f;
                const float a = kPipAt * IM_PI / 180.0f;
                const ImVec2 pip(mid.x + std::cos(a) * p.S(kR), mid.y + std::sin(a) * p.S(kR));
                p.list->AddCircleFilled(pip, p.S(kPip + 2.0f), HudFade(IM_COL32(14, 8, 4, 230), p.alpha), 24);
                if (dodge >= 1.0f) {
                    p.list->AddCircleFilled(pip, p.S(kPip), HudFade(kHudGold, p.alpha), 24);
                    p.list->AddCircle(pip, p.S(kPip), HudFade(IM_COL32(255, 246, 230, 200), p.alpha), 24, std::max(1.0f, p.S(1.2f)));
                } else {
                    p.list->AddCircle(pip, p.S(kPip - 1.5f), HudFade(IM_COL32(255, 255, 255, 40), p.alpha), 24, std::max(1.0f, p.S(2.0f)));
                    p.list->PathArcTo(pip, p.S(kPip - 1.5f), -IM_PI * 0.5f, -IM_PI * 0.5f + 2.0f * IM_PI * dodge, 24);
                    p.list->PathStroke(HudFade(kHudGold, p.alpha), 0, std::max(1.0f, p.S(3.0f)));
                }
            }
        }
        const auto centred = [&](ImFont* font, float size, float y, ImU32 colour, const std::string& text) {
            p.Text(font, size, kMid - HudPen::W(font, size, text.c_str()) * 0.5f, y, colour, text.c_str());
        };
        if (gauge.down) {
            // Down: the seconds that are left, in place of the gun.
            centred(p.display, 52.0f, 58.0f, health, std::to_string(static_cast<int>(std::ceil(r.downSeconds))));
            centred(p.value, 15.0f, 122.0f, kHudWhite, "SECONDS");
        } else {
            gunlooks::MenuPicture pic;
            if (m.gun && p.list && device && r.item != 0 &&
                ((!named.empty() && gunlooks::MenuPictureOfNamed(device, named, pic)) || gunlooks::MenuPictureOf(device, r.item, pic))) {
                constexpr float kSide = 88.0f, kTop = 36.0f;
                p.list->AddImage(static_cast<ImTextureID>(pic.texture), p.P(kMid - kSide * 0.5f, kTop), p.P(kMid + kSide * 0.5f, kTop + kSide),
                                 ImVec2(pic.u0, pic.v0), ImVec2(pic.u1, pic.v1), HudFade(IM_COL32(255, 255, 255, 255), p.alpha));
            }
            if (m.ammo) {
                const ownhud::Ammo a = ownhud::AmmoOf(r.kind, r.gun, r.infinite, r.loaded, r.reserve);
                if (a.endless) {
                    // Never runs out: the sign as two rings (no font of ours has it).
                    if (p.list) {
                        for (const float side : {-1.0f, 1.0f}) p.list->AddCircle(p.P(kMid + side * 9.0f, 138.0f), p.S(8.0f), HudFade(kHudWhite, p.alpha), 24, p.S(3.0f));
                    }
                } else if (!a.loaded.empty()) {
                    constexpr float kLoaded = 30.0f, kReserve = 19.0f;
                    const float gap = a.reserve.empty() ? 0.0f : 6.0f;
                    const float w = HudPen::W(p.display, kLoaded, a.loaded.c_str()) + gap + HudPen::W(p.value, kReserve, a.reserve.c_str());
                    float x = kMid - w * 0.5f;
                    x += p.Text(p.display, kLoaded, x, 118.0f, a.out ? kHudRed : kHudWhite, a.loaded.c_str()) + gap;
                    if (!a.reserve.empty()) p.Text(p.value, kReserve, x, 128.0f, kHudDim, a.reserve.c_str());
                }
            }
            if (r.overheated) DrawHudWord(p, "OVERHEAT", 13.0f, kMid, 98.0f, kHudRed, kHudWhite);
            else if (r.empty) DrawHudWord(p, "EMPTY", 13.0f, kMid, 98.0f, kHudRed, kHudWhite);
            else if (const char* word = RingWord(r)) DrawHudWord(p, word, 13.0f, kMid, 98.0f, kHudGold, kHudInk);
        }
        // The tag: your name, health's condition and its heartbeat, then the number and what it is worth.
        if (m.number && p.list) {
            constexpr float kNumber = 22.0f, kName = 13.0f, kWord = 12.0f, kBeat = 30.0f;
            HudPen measure = p;
            measure.list = nullptr;
            const char* word = gauge.down ? nullptr : ownhud::ConditionWord(shade);
            const float numberW = gauge.down ? HudPen::W(p.display, kNumber, "DYING") : DrawHealthNumber(measure, 0.0f, 0.0f, shown, r.max, kNumber, kHudWhite);
            const float nameW = name.empty() ? 0.0f : HudPen::W(p.value, kName, name.c_str());
            const float wordW = word ? HudPen::W(p.value, kWord, word) : 0.0f;
            const float wordX = nameW > 0.0f ? nameW + 7.0f : 0.0f, beatX = wordX + (word ? wordW + 8.0f : 0.0f);
            const float w = std::max(numberW, beatX + kBeat) + 30.0f;
            // It stays on the screen: from its place over the ring's lower right, further left when the number is long.
            const float edge = (hudlayout::kWidth - ownhud::kScreenEdge - (p.x0 - slid)) / p.scale;
            const float x = std::min(ownhud::kTagX, edge - w), top = ownhud::kTagTop;
            p.Slab(x, top, x + w, top + ownhud::kTagHeight, IM_COL32(28, 18, 11, 214), 9.0f);
            DrawTab(p, x, top, top + ownhud::kTagHeight, 12.0f, 9.0f, health);
            if (!name.empty()) p.Text(p.value, kName, x + 18.0f, top + 5.0f, kHudGold, name.c_str());
            if (word) p.Text(p.value, kWord, x + 18.0f + wordX, top + 6.0f, health, word);
            DrawHeartbeat(p, x + 18.0f + beatX, top + 12.5f, kBeat, 5.5f, shade, health, now);
            if (gauge.down) p.Text(p.display, kNumber, x + 16.0f, top + 19.0f, kHudRed, "DYING");
            else DrawHealthNumber(p, x + 16.0f, top + 19.0f, shown, r.max, kNumber, shade == ownhud::kDanger ? kHudRed : kHudWhite);
            if (const ownhud::MaxWatch& max = st.max; max.Shown(now)) {
                const std::string text = max.Text();
                const float cw = HudPen::W(p.value, 14.0f, text.c_str()) + 18.0f, cx = std::min(x + 10.0f, edge - cw);
                const float rise = 8.0f * ownhud::SlideOut(max.at, now);  // it slides up off the tag
                HudPen chip = p;
                chip.alpha = p.alpha * ownhud::Pop(max.at, now, ownhud::MaxWatch::kShown - 0.6);
                chip.Slab(cx, top - 23.0f + rise, cx + cw, top - 3.0f + rise, max.change > 0 ? kHudGood : kHudRed, 5.0f);
                chip.Text(p.value, 14.0f, cx + 9.0f, top - 21.0f + rise, max.change > 0 ? kHudInk : kHudWhite, text.c_str(), 1.0f, false);
            }
        }
        return ImVec2(ownhud::kRingBox, ownhud::kRingBox);
    });
}

void DrawPartnerHealth(const HudCanvas& c, const hudlayout::PartnerHealth& m, const cockpithud::Ring& r, const std::string& name, int face,
                       const OwnHudSeat& st, float alpha, double now, const char* status = nullptr) {
    IDirect3DDevice9* device = overlay::FrameDevice();
    const ownhud::Gauge gauge = ownhud::GaugeOf(r.hp, r.max, r.lagging, r.downSeconds, r.downTotal);
    const ownhud::Shade shade = gauge.down ? ownhud::kDanger : ownhud::ShadeOf(r.hp, r.max);
    const ImU32 health = ShadeNow(shade, now);
    const int shown = gauge.down ? r.hp : st.partnerHp.Shown(now);
    const float hit = st.partnerChange.Hit(now), heal = st.partnerChange.Heal(now);
    DrawHudModule(c, m, alpha, 1.0f, [&](const HudPen& p, ImVec2) {
        constexpr float kW = ownhud::kPanelWidth, kH = ownhud::kPanelHeight, kFace = ownhud::kPanelFace;
        constexpr float kX = ownhud::kPanelFace + ownhud::kPanelFaceGap;  // the plate's left
        // Their face (r-partner "face"): their costume's bust, a mod skin's own picture, in a slanted frame with the gold hairline;
        // red while they are down.
        {
            constexpr float kTop = (kH - kFace) * 0.5f, kSlant = kFace * 0.16f;
            p.Slab(0.0f, kTop, kFace, kTop + kFace, kHudSlab, kSlant);
            const ImVec2 a = p.P(kSlant, kTop), b = p.P(kFace, kTop), cc = p.P(kFace - kSlant, kTop + kFace), d = p.P(0.0f, kTop + kFace);
            if (p.list && device && face >= 0) {
                const portraits::Portrait pic = portraits::Get(device, face);
                const ownhud::FaceCrop uv = ownhud::FaceOf(static_cast<float>(pic.width), static_cast<float>(pic.height));
                if (pic.texture && uv.u1 > uv.u0) {
                    const float k = (uv.u1 - uv.u0) * kSlant / kFace;
                    p.list->AddImageQuad(static_cast<ImTextureID>(pic.texture), a, b, cc, d, ImVec2(uv.u0 + k, uv.v0), ImVec2(uv.u1, uv.v0),
                                         ImVec2(uv.u1 - k, uv.v1), ImVec2(uv.u0, uv.v1), HudFade(IM_COL32(255, 255, 255, 255), p.alpha));
                }
            }
            if (p.list) {
                if (gauge.down) p.list->AddQuadFilled(a, b, cc, d, HudFade(IM_COL32(150, 24, 12, 120), p.alpha * (0.6f + 0.4f * static_cast<float>(std::sin(now * 6.0)))));
                p.list->AddQuad(a, b, cc, d, HudFade(IM_COL32(239, 199, 122, 190), p.alpha), std::max(1.0f, p.S(1.2f)));
            }
        }
        p.Slab(kX, 0.0f, kW, kH, IM_COL32(28, 18, 11, 214), 8.0f);
        // Their name, then health's condition when there is room (READY or HELP at the right goes first).
        const char* ready = gauge.down ? nullptr : RingWord(r);
        const float readyW = ready ? HudPen::W(p.value, 14.0f, ready) + 16.0f : 0.0f;
        const float nameW = p.Text(p.value, 16.0f, kX + 16.0f, 4.0f, kHudGold, name.empty() ? "PARTNER" : name.c_str());
        if (!gauge.down) {
            const char* word = ownhud::ConditionWord(shade);
            const float wordX = kX + 16.0f + nameW + 7.0f;
            if (wordX + HudPen::W(p.value, 13.0f, word) <= kW - 10.0f - readyW) p.Text(p.value, 13.0f, wordX, 5.5f, health, word);
        }
        if (gauge.down) {
            const std::string left = status ? status : "DYING  " + std::to_string(static_cast<int>(std::ceil(r.downSeconds))) + " S";
            p.Text(p.display, 22.0f, kX + 14.0f, 21.0f, health, left.c_str());
        } else {
            DrawHealthNumber(p, kX + 14.0f, 21.0f, shown, r.max, 22.0f, shade == ownhud::kDanger ? kHudRed : kHudWhite);
            if (ready) DrawHudWord(p, ready, 14.0f, kW - 8.0f - readyW * 0.5f, 3.0f, kHudGold, kHudInk);
        }
        // A flat bar: the whole of it is their whole health, as the ring's lap is yours; lit, with a glow, a tick every tenth.
        constexpr float kBx = kX + 12.0f, kBy = 51.0f, kEnd = kW - 12.0f, kThick = 8.0f;
        const auto at = [&](float share) { return kBx + (kEnd - kBx) * std::clamp(share, 0.0f, 1.0f); };
        const float fill = gauge.down ? gauge.fill : ownhud::Share(shown, r.max), chip = std::max(fill, gauge.chip);
        p.Fill(kBx - 1.0f, kBy - 1.0f, kEnd + 1.0f, kBy + kThick + 1.0f, IM_COL32(0, 0, 0, 150));
        if (chip > std::max(fill, gauge.fill)) p.Fill(at(std::max(fill, gauge.fill)), kBy, at(chip), kBy + kThick, TakenColour(gauge));
        if (fill > 0.0f) {
            p.Fill(kBx, kBy - 2.0f, at(fill), kBy + kThick + 2.0f, hudfinish::Faded(health, 0.22f + 0.3f * heal));
            p.Fill(kBx, kBy, at(fill), kBy + kThick, health);
            if (p.list) {
                hudfinish::Quad(p.list, p.P(kBx, kBy), p.P(at(fill), kBy), p.P(at(fill), kBy + kThick * 0.5f), p.P(kBx, kBy + kThick * 0.5f),
                                HudFade(IM_COL32(255, 255, 255, 90), p.alpha), HudFade(IM_COL32(255, 255, 255, 0), p.alpha));
            }
        }
        if (hit > 0.0f) p.Fill(kBx, kBy, at(chip), kBy + kThick, hudfinish::Faded(IM_COL32(255, 255, 255, 255), 0.85f * hit));
        if (heal > 0.0f) p.Fill(kBx, kBy, at(fill), kBy + kThick, hudfinish::Faded(IM_COL32(234, 255, 217, 255), 0.7f * heal));
        for (int k = 1; k < ownhud::kNotches; ++k) {
            const float tx = at(static_cast<float>(k) / ownhud::kNotches), half = ownhud::BoldNotch(k) ? 0.9f : 0.6f;
            p.Fill(tx - half, kBy, tx + half, kBy + kThick, IM_COL32(14, 8, 4, 200));
        }
        return ImVec2(kW, kH);
    });
}

// The perks at work: an icon each, two by two from the lower right, what it adds under it; the bar under an icon is its last
// seconds (the fix to "Not on the screen at all"). Each slides in from the right as it starts to work.
void DrawOwnPerks(const HudCanvas& c, const hudlayout::Perks& m, const std::vector<ownhud::PerkIcon>& icons, OwnHudSeat& st, float alpha, double now,
                  int frame) {
    if (icons.empty()) return;
    IDirect3DDevice9* device = overlay::FrameDevice();
    DrawHudModule(c, m, alpha, 1.0f, [&](const HudPen& p, ImVec2) {
        constexpr float kCell = ownhud::kPerkCell, kGap = ownhud::kPerkGap, kRow = ownhud::kPerkRow;
        const int rows = (static_cast<int>(icons.size()) + 1) / 2;
        const float w = kCell * 2.0f + kGap, h = kRow * static_cast<float>(rows);
        if (!p.list) return ImVec2(w, h);
        std::map<std::string, int> shown;  // perks with one icon (the skull's eleven) each slide in on their own
        for (std::size_t i = 0; i < icons.size(); ++i) {
            const ownhud::PerkIcon& icon = icons[i];
            const float out = st.perkIn[icon.icon + "#" + std::to_string(shown[icon.icon]++)].See(now, frame);
            HudPen cell = p;
            cell.alpha = p.alpha * (1.0f - out);
            const float x = w - kCell - (i % 2 == 0 ? 0.0f : kCell + kGap) + 18.0f * out, y = h - kRow * static_cast<float>(i / 2 + 1);
            cell.Slab(x, y, x + kCell, y + kCell, icon.saved ? IM_COL32(110, 30, 18, 232) : kHudSlab, 5.0f);
            cell.Slab(x, y + kCell - 3.5f, x + kCell, y + kCell, icon.saved ? kHudRed : kHudAccent, 0.5f);
            if (device) {
                if (const auto texture = icons::Texture(device, icon.icon)) {
                    cell.list->AddImage(static_cast<ImTextureID>(texture), cell.P(x + 5.0f, y + 3.0f), cell.P(x + kCell - 5.0f, y + kCell - 7.0f), ImVec2(0, 0),
                                        ImVec2(1, 1), HudFade(IM_COL32(255, 255, 255, 255), cell.alpha));
                }
            }
            if (icon.left >= 0.0f) cell.Fill(x, y + kCell - 3.5f, x + kCell * icon.left, y + kCell, kHudGold);
            const float lw = HudPen::W(p.value, 12.0f, icon.label.c_str());
            if (!icon.label.empty()) cell.Text(p.value, 12.0f, x + (kCell - lw) * 0.5f, y + kCell, icon.saved ? kHudWarn : kHudWhite, icon.label.c_str());
        }
        return ImVec2(w, h);
    });
}

// The counter's jolt as a kill takes a number off it (q-kill), and its way in at an arena's start.
ownhud::CountWatch g_countWatch;
ownhud::AppearWatch g_counterIn;

void DrawOwnCounter(const HudCanvas& c, double now) {
    const TopCount& t = g_topCount;
    if ((t.number.empty() && t.label.empty() && t.notice.empty()) || !MercCounterShows()) return;
    g_countWatch.See(t.number, t.enemies, now);
    const hudlayout::Counter m = OwnPlace(g_hudLayout.counter, c, false, 0);
    const float in = g_counterIn.See(now, ImGui::GetFrameCount()), jolt = g_countWatch.Jolt(now);
    const bool gold = ownhud::CountGold(t.number, t.enemies);
    DrawHudModule(c, hudlayout::Slid(m, in, 20.0f), 1.0f - in, 1.0f, [&](const HudPen& p, ImVec2 size) {
        const float numberW = HudPen::W(p.display, 46.0f, t.number.c_str()), labelW = HudPen::W(p.value, 14.0f, t.label.c_str());
        const float noticeW = t.notice.empty() ? 0.0f : HudPen::W(p.value, 14.0f, t.notice.c_str()) + 28.0f;
        const float w = std::max({t.number.empty() ? 0.0f : numberW + 48.0f, labelW + 22.0f, noticeW});
        float y = 0.0f;
        if (!t.number.empty() || !t.label.empty()) {
            if (!t.number.empty()) {
                // The number between two accent ticks; a kill knocks it down and back, gold at three enemies or fewer.
                p.Slab((w - numberW) * 0.5f - 22.0f, 6.0f, (w - numberW) * 0.5f - 14.0f, 36.0f, kHudAccent, 5.0f);
                p.Slab((w + numberW) * 0.5f + 14.0f, 6.0f, (w + numberW) * 0.5f + 22.0f, 36.0f, kHudAccent, 5.0f);
                const float px = 46.0f * (1.0f + 0.12f * jolt), nw = HudPen::W(p.display, px, t.number.c_str());
                const ImU32 colour = t.hurry ? kHudRed : gold ? kHudGold : kHudWhite;
                p.Text(p.display, px, (w - nw) * 0.5f, -6.0f + 7.0f * jolt - (px - 46.0f) * 0.5f, hudfinish::Mix(colour, kHudWhite, 0.6f * jolt), t.number.c_str());
            }
            if (labelW > 0.0f) {
                // On a plate of its own: a bright sky takes words without one.
                p.Slab((w - labelW) * 0.5f - 11.0f, 47.0f, (w + labelW) * 0.5f + 11.0f, 65.0f, IM_COL32(28, 18, 11, 170), 4.0f);
                p.Text(p.value, 14.0f, (w - labelW) * 0.5f, 49.0f, kHudWhite, t.label.c_str());
            }
            y = ownhud::kCountHeight;
        }
        if (noticeW > 0.0f) {
            p.Slab((w - noticeW) * 0.5f, y + 2.0f, (w + noticeW) * 0.5f, y + 24.0f, kHudSlab, 6.0f);
            p.Text(p.value, 14.0f, (w - noticeW) * 0.5f + 14.0f, y + 5.0f, kHudGold, t.notice.c_str(), 1.0f, false);
            y += 26.0f;
        }
        (void)size;
        return ImVec2(w, y);
    });
    const bool top = m.anchor == hudlayout::Anchor::TopLeft || m.anchor == hudlayout::Anchor::TopCenter || m.anchor == hudlayout::Anchor::TopRight;
    if (top && m.anchor == hudlayout::Anchor::TopCenter) {
        const float h = (t.number.empty() && t.label.empty() ? 0.0f : ownhud::kCountHeight) + (t.notice.empty() ? 0.0f : 26.0f);
        g_ownCounterBottom = m.y + h * m.scale * c.text;
    }
}

// The perks at work of `seat`'s player (online: this PC's), their health known.
std::vector<ownhud::PerkIcon> OwnPerksNow(int seat, bool split, const cockpithud::Ring& r, double now) {
    const std::optional<double> share = r.max > 0 ? std::optional<double>(static_cast<double>(r.hp) / r.max) : std::nullopt;
    std::vector<rm::ActivePerk> active;
    std::vector<ownhud::PerkIcon> icons;
    if (g->run->HasActiveRun()) {
        rm::SeatScope scope(*g->run, split ? seat : 0);
        active = g->run->ActivePerks(now, share);
    } else if (g->onlineWave.isHost) {
        if (auto* session = OnlineHostSpecialsSession()) {
            (void)session->WithSeatRun(0, [&](rm::RunController& run) { active = run.ActivePerks(now, share); });
        }
    } else {
        if (g_onlineGuestCheatDeaths.generation == g->matchGeneration && now >= g_onlineGuestCheatDeaths.savedAt &&
            now - g_onlineGuestCheatDeaths.savedAt < rm::kActivePerkSaved) {
            icons.push_back({ownhud::kPerkNoIcon, "SAVED",
                             static_cast<float>(1.0 - (now - g_onlineGuestCheatDeaths.savedAt) / rm::kActivePerkSaved), true});
        }
        if (const auto& hud = g->onlineWave.combatHud) active = ownhud::PerksFromWire(*g->content, hud->perks);
    }
    for (ownhud::PerkIcon& icon : ownhud::PerkIcons(*g->content, active)) {
        if (static_cast<int>(icons.size()) < ownhud::kPerkIcons) icons.push_back(std::move(icon));
    }
    OwnHudSeat& st = g_ownHudSeats[static_cast<std::size_t>(std::clamp(seat, 0, 1))];
    std::string said;
    for (const auto& a : active) said += (said.empty() ? "" : ", ") + a.id;
    if (said != st.lastPerks && now - st.perksToldAt > 2.0) {
        if (!said.empty()) RM_LOGI("own hud: %s's perks at work: %s", split ? (seat == 0 ? "player 1" : "player 2") : "your", said.c_str());
        st.lastPerks = said;
        st.perksToldAt = now;
    }
    return icons;
}

// The named gun in `seat`'s hands (its own picture), by the run's record; online by the host's masks.
std::string NamedInHands(int seat, bool split, std::uint32_t item) {
    if (g->run->HasActiveRun()) {
        const rm::NamedWeaponDef* def = nullptr;
        if (split) {
            SeatTurn turn(seat);
            def = RecordNamedGun(EquippedGunSlot());
        } else {
            def = RecordNamedGun(EquippedGunSlot());
        }
        return def != nullptr ? def->id : std::string();
    }
    if (const auto& hud = g->onlineWave.combatHud) {
        for (const auto& held : online_gun_looks::HeldOf(*g->content, hud->named[g->onlineWave.isHost ? 0 : 1])) {
            // The launcher's record is 0x010C whatever round it holds (launcher_record.h): the Thunderclap named by either.
            if (launcher_record::RecordItemId(held.item) == launcher_record::RecordItemId(item)) return held.named->id;
        }
    }
    return std::string();
}

// UNRANKED (the Unranked runs for mods workshop, 2026-12-24, "show": "UNRANKED under the enemy counter all run"): a dust tag at
// the top middle, under the mod's own counter when it shows, else where the game's counter ends; what goes under the counter
// (a Bonus Time card, loot) goes under the tag. With the game's own HUD too. One view only: split screen's is on the divider
// (DrawSplitUnrankedTag).
bool UnrankedTagShows() {
    if (!g->match.inMatch || !(g->run->HasActiveRun() || InRogueOnlineMatch()) || !UnrankedRunNow()) return false;
    return !matchui::IsOpen() && !matchui::PauseMenuOpen() && !mapeditor::Open();
}
constexpr float kUnrankedTagHeight = 20.0f;
float DrawUnrankedTagAt(const HudCanvas& c, hudlayout::Module m) {
    DrawHudModule(c, m, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
        const float w = HudPen::W(p.value, 13.0f, "UNRANKED") + 24.0f;
        p.Slab(0.0f, 0.0f, w, kUnrankedTagHeight, IM_COL32(233, 193, 112, 230), 5.0f);
        p.Text(p.value, 13.0f, 12.0f, 3.0f, kHudInk, "UNRANKED", 1.0f, false);
        return ImVec2(w, kUnrankedTagHeight);
    });
    return kUnrankedTagHeight * m.scale * c.text;
}
void DrawUnrankedTag(const HudCanvas& c) {
    if (SplitHudNow() || !UnrankedTagShows()) return;
    hudlayout::Module m;
    m.anchor = hudlayout::Anchor::TopCenter;
    m.y = g_ownCounterBottom > 0.0f ? g_ownCounterBottom + 4.0f : 100.0f;
    g_ownCounterBottom = m.y + DrawUnrankedTagAt(c, m);
}

// Split screen's (bug report 2026-12-24, "Unranked Mode Icon/Watermark in Middle of P1 Screen", TarantulaFudge): the halves
// have no counter at the top middle (the team strip on the divider counts the enemies), so the tag stood alone at the top of
// player 1's view all run. On the divider instead, its middle on the strip's: right of the team strip (DrawInfoPanel draws it
// before this), where it last was while the strip is not drawn (an arena's countdown and results: the tag does not jump), not
// yet until the strip's first frame; the info panel off (MOD SETTINGS), in the divider's middle.
void DrawSplitUnrankedTag() {
    static float stripRight = 0.0f;  // the team strip's right edge as last drawn, layout units (0: none yet)
    static int toldMatch = -1;       // the log's, once a match
    if (!SplitHudNow() || !UnrankedTagShows()) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    if (g_teamStripBox) stripRight = (g_teamStripBox->x + g_teamStripBox->width - c.ox) / c.base;
    const bool beside = g->settings.infoPanel;
    if (beside && stripRight <= 0.0f) return;
    if (toldMatch != g->matchGeneration && (g_teamStripBox || !beside)) {
        if (beside) RM_LOGI("unranked: split screen's UNRANKED tag on the divider, right of the team strip (its edge at %.0f of 1280)", stripRight);
        else RM_LOGI("unranked: split screen's UNRANKED tag in the divider's middle (the info panel is off)");
        toldMatch = g->matchGeneration;
    }
    hudlayout::Module m;
    m.y = 360.0f - kUnrankedTagHeight * m.scale * c.text * 0.5f;
    if (beside) {
        m.anchor = hudlayout::Anchor::TopLeft;
        m.x = stripRight + 6.0f;
    } else {
        m.anchor = hudlayout::Anchor::TopCenter;
    }
    (void)DrawUnrankedTagAt(c, m);
}

// Read the same player's side the game's item draw uses (0x00765AA0). The cockpit can have been moved
// independently by HUD RIGHT. Online the local player's slot need not be zero.
pickuphud::Side PickupSideNow() {
    if (!g->match.inMatch || SplitHudNow() || matchui::IsOpen()) return pickuphud::Side::None;
    for (int slot = 0; slot < 4; ++slot) {
        if (!matchui::PickupPromptVisible(slot)) continue;
        const auto player = engine::HumanPlayerInSlot(slot);
        if (player) return ReadOr<std::uint8_t>(player + re5::addr::kPlayerHudSide, 0) ? pickuphud::Side::Right : pickuphud::Side::Left;
    }
    return pickuphud::Side::None;
}

void DrawOwnHud(double now) {
    // The skills draw with either HUD. Decide before the RE5 HUD's early return.
    const auto side = PickupSideNow();
    if (side != g_pickupSide && side != pickuphud::Side::None)
        RM_LOGI("hud: pickup picture visible on the %s, reserving the bottom %.0f for RE5", side == pickuphud::Side::Left ? "left" : "right",
                pickuphud::kClearance);
    g_pickupSide = side;
    g_ownHudTop = {};
    g_ownCounterBottom = 0.0f;
    g_ownRingAt.reset();
    g_teamStripBox.reset();  // DrawInfoPanel's, after this
    HudCanvas c;
    if (!HudCanvasNow(c)) return;  // nothing can be drawn: the game's ring stays
    if (!OwnHudOn()) {
        DrawUnrankedTag(c);  // the game's HUD: the tag under its counter
        return;
    }
    if (g_hudLayout.health.on) cockpithud::KeepHidden();
    if (matchui::IsOpen() || matchui::PauseMenuOpen() || mapeditor::Open()) return;
    if (OwnCounterOn()) DrawOwnCounter(c, now);
    DrawUnrankedTag(c);
    if (!g_hudLayout.health.on) return;
    const bool split = SplitHudNow();
    const int frame = ImGui::GetFrameCount();  // what slides in (ownhud::AppearWatch)
    // A fight under way, and the run it is of: what a maximum that changes counts in (ownhud::MaxWatch).
    const bool local = g->run->HasActiveRun();
    const bool fighting = local ? g->run->phase() == rm::Phase::ArenaActive : g->onlineWave.displayPhase == 1;
    const std::string runKey = local ? g->run->state().run_id : "online " + std::to_string(OnlineRunKey());
    const auto nameOf = [](std::uintptr_t unit) {
        const auto it = g_ringNames.find(unit);
        return it != g_ringNames.end() ? it->second : std::string();
    };
    const auto faceOf = [](std::uintptr_t unit) {
        const auto it = g_ringFaces.find(unit);
        return it != g_ringFaces.end() ? it->second : -1;
    };
    for (int seat = 0; seat < (split ? 2 : 1); ++seat) {
        const std::uintptr_t player = split ? engine::HumanPlayerInSlot(seat) : 0;
        if (split && !player) continue;
        const auto view = cockpithud::Now(player);
        if (!view) continue;
        const cockpithud::Ring& own = *view->rings[0];
        const float alpha = static_cast<float>(view->alpha);
        OwnHudSeat& st = g_ownHudSeats[static_cast<std::size_t>(seat)];
        st.max.See(runKey, own.unit, own.max, fighting, now);
        st.hp.See(own.unit, own.hp, now);
        st.change.See(own.unit, own.hp, fighting, now);
        const hudlayout::Health health = OwnPlace(g_hudLayout.health, c, split, seat);
        const float ringIn = st.ringIn.See(now, frame);  // from its side as a fight's HUD comes
        const hudlayout::Health slidHealth = hudlayout::Slid(health, ringIn);
        const float ringBox = ownhud::kRingBox * health.scale * c.text;
        const float slid = hudlayout::Place(slidHealth, ringBox, ringBox).x - hudlayout::Place(health, ringBox, ringBox).x;
        DrawOwnRing(c, slidHealth, own, nameOf(own.unit), NamedInHands(seat, split, own.item), st, alpha * (1.0f - ringIn), slid, now);
        DrawOwnPerks(c, OwnPlace(g_hudLayout.perks, c, split, seat), OwnPerksNow(seat, split, own, now), st, alpha, now, frame);
        const float half = split && seat == 0 ? kSplitHalfLines : 0.0f;
        float top = 0.0f;
        const auto reach = [&](const hudlayout::Module& m, float height) {
            if (m.on && m.anchor == hudlayout::Anchor::BottomRight) top = std::max(top, m.y - half + height * m.scale * c.text);
        };
        reach(health, ownhud::kRingBox * 0.5f + ownhud::kRingOuter);
        if (!split) {
            const float scale = health.scale * c.text, box = ownhud::kRingBox * scale;
            const hudlayout::Point at = hudlayout::Place(health, box, box);
            g_ownRingAt = hudlayout::Point{at.x + (ownhud::kRingBox * 0.5f - ownhud::kRingOuter) * scale, at.y + box * 0.5f};
        }
        const auto group = !split && InRogueOnlineMatch() ? netprobe::CurrentGroup() : online_roster::Group{};
        if (!group.Pair() && group.localRunSeat >= 0) {
            const auto units = OnlineGroupUnits(group, own.unit);
            for (int i = 0; i < group.players; ++i) {
                const int row = ownhud::PartnerRow(group.players, group.localRunSeat, i);
                if (row < 0) continue;
                auto& slot = g_ownHudPartners[i];
                auto partner = OwnPlace(g_hudLayout.partnerHealth, c, false, 0);
                partner.y += row * (ownhud::kPanelHeight + 5.0f) * partner.scale * c.text;
                const auto unit = units[i];
                const auto hp = unit ? engine::ReadHp(unit) : std::nullopt;
                const bool fallen = (g->onlineWave.fallenSeats & (1u << i)) != 0;
                cockpithud::Ring other{};
                other.unit = unit;
                other.hp = fallen || !hp || hp->hp <= 0 ? 1 : hp->hp;
                other.max = hp ? hp->max : 0;
                other.lagging = other.hp;
                const char* status = fallen ? "DOWN / DRONE" : !hp ? "RESERVED" : "DOWN";
                slot.partnerHp.See(unit, other.hp, now);
                slot.partnerChange.See(unit, other.hp, fighting && hp.has_value(), now);
                const float slide = slot.partnerIn.See(now, frame);
                const auto peer = online_sessions::PartySeat(group.seats[i]);
                std::string name = online_lobby::ShowableName(sendlogs::DecodeName(peer.name), nameOf(unit));
                if (name.size() > 10) {
                    name.resize(10);
                    if (static_cast<unsigned char>(name.back()) >= 0xC0) name.pop_back();
                }
                int face = faceOf(unit);
                if (face < 0 && !peer.wear.empty()) {
                    const auto pick = GroupPick(group.seats[i]);
                    face = OutfitPortrait(pick.character, pick.skin);
                }
                const std::string skill = SquadSkill(i, now);
                const std::string label = "P" + std::to_string(i + 1) + "  " + name.substr(0,skill.empty() ? name.size() : 6) +
                                          (skill.empty() ? "" : "  " + skill);
                DrawPartnerHealth(c, hudlayout::Slid(partner, slide), other, label, face, slot, alpha * (1.0f - slide), now, status);
                reach(partner, ownhud::kPanelHeight);
            }
        } else if (view->rings[1]) {
            const cockpithud::Ring& other = *view->rings[1];
            st.partnerHp.See(other.unit, other.hp, now);
            st.partnerChange.See(other.unit, other.hp, fighting, now);
            const hudlayout::PartnerHealth partner = OwnPlace(g_hudLayout.partnerHealth, c, split, seat);
            const float partnerIn = st.partnerIn.See(now, frame);
            DrawPartnerHealth(c, hudlayout::Slid(partner, partnerIn), other, nameOf(other.unit), faceOf(other.unit), st, alpha * (1.0f - partnerIn), now);
            reach(partner, ownhud::kPanelHeight);
        }
        g_ownHudTop[static_cast<std::size_t>(seat)] = top;
    }
}
