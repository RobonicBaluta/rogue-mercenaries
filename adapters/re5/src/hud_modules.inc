// The single-view arena HUD as modules (hud_layout.h; the page "HUD Builder", 2026-11-29: "make it modular for me to add
// hud elements with options for each one"). Each module is measured, placed by its anchor in the game's 1280x720 units,
// then drawn at its scale and opacity. Included by mod.cpp before DrawInfoPanel (split screen keeps its compact strips).

hudlayout::Layout g_hudLayout = hudlayout::Defaults();
pickuphud::Side g_pickupSide = pickuphud::Side::None;  // sampled once per overlay frame, before drawing either corner
// The mod's own health ring and counter (own_hud_draw.inc, drawn first in the frame): what they take of the corner and the top
// middle, for the cards that share them.
float UnderCounter(float y);
extern std::array<float, 2> g_ownHudTop;
extern std::optional<hudlayout::Point> g_ownRingAt;

void LoadHudLayout(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        RM_LOGI("hud: %s not found: refined A's layout", rm::PathText(file).c_str());
        return;
    }
    nlohmann::json doc;
    try {
        in >> doc;
    } catch (const std::exception& e) {
        RM_LOGW("hud: %s: %s (refined A's layout)", rm::PathText(file).c_str(), e.what());
        return;
    }
    std::vector<std::string> errors;
    g_hudLayout = hudlayout::Parse(doc, &errors);
    for (const auto& e : errors) RM_LOGW("hud: %s", e.c_str());
    RM_LOGI("hud: layout from %s (%zu values kept at refined A's)", rm::PathText(file).c_str(), errors.size());
}

ImU32 HudFade(ImU32 colour, float alpha) {
    const float a = static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
}

// One drawing pass of a module: measuring (no list) or drawing with its corner at (x0, y0), game units.
struct HudPen {
    ImDrawList* list = nullptr;
    float base = 1.0f, ox = 0.0f, oy = 0.0f;  // the 1280x720 box on the screen
    float scale = 1.0f, alpha = 1.0f;
    float x0 = 0.0f, y0 = 0.0f;
    ImFont* body = nullptr;   // ImGui's own: labels
    ImFont* value = nullptr;  // the menus' font: numbers and names
    ImFont* display = nullptr;  // the titles' face (Anton): the score, the rank
    [[nodiscard]] ImVec2 P(float x, float y) const { return {ox + (x0 + x * scale) * base, oy + (y0 + y * scale) * base}; }
    [[nodiscard]] float S(float v) const { return v * scale * base; }
    static float W(ImFont* f, float size, const char* text) { return f->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x; }
    // Words; with a shadow, the finish's soft one (hud_finish.h).
    float Text(ImFont* f, float size, float x, float y, ImU32 colour, const char* text, float a = 1.0f, bool shadow = true) const {
        if (list && a > 0.0f) {
            const ImVec2 at = P(x, y);
            if (shadow) hudfinish::SoftText(list, f, S(size), at, colour, text, alpha * a, S(1.0f));
            else list->AddText(f, S(size), at, HudFade(colour, alpha * a), text);
        }
        return W(f, size, text);
    }
    void Fill(float x0_, float y0_, float x1, float y1, ImU32 colour, float round = 0.0f) const {
        if (list) list->AddRectFilled(P(x0_, y0_), P(x1, y1), HudFade(colour, alpha), S(round));
    }
    void Frame(float x0_, float y0_, float x1, float y1, ImU32 colour, float round = 0.0f) const {
        if (list) list->AddRect(P(x0_, y0_), P(x1, y1), HudFade(colour, alpha), S(round), 0, std::max(1.0f, S(1.0f)));
    }
    // Kijuju Heat's slab: leaning right by `slant` (its top starts `slant` in, its bottom ends `slant` short), finished: its fall
    // of light, and on a dark plate the gold hairline, the line under and the grit (hud_finish.h).
    void Slab(float x0_, float y0_, float x1, float y1, ImU32 colour, float slant) const {
        if (list) hudfinish::Plate(list, P(x0_ + slant, y0_), P(x1, y0_), P(x1 - slant, y1), P(x0_, y1), HudFade(colour, alpha), S(1.0f));
    }
    // The same shape in one flat colour: an edge drawn under a slab (the announcer's stamp), not a plate of its own.
    void FlatSlab(float x0_, float y0_, float x1, float y1, ImU32 colour, float slant) const {
        if (list) list->AddQuadFilled(P(x0_ + slant, y0_), P(x1, y0_), P(x1 - slant, y1), P(x0_, y1), HudFade(colour, alpha));
    }
};

struct HudCanvas {
    ImDrawList* list = nullptr;
    float base = 1.0f, ox = 0.0f, oy = 0.0f, text = 1.0f;
    ImFont* body = nullptr;
    ImFont* value = nullptr;
    ImFont* display = nullptr;
};

// Measures the module (fn with no list), places it by its anchor, then draws it. fn(pen, size) returns the module's size
// in its own units (before its scale); drawing, it gets the measured size.
template <class Fn>
void DrawHudModule(const HudCanvas& c, const hudlayout::Module& m, float alpha, float pop, Fn&& fn) {
    if (!m.on || alpha <= 0.0f) return;
    HudPen pen;
    pen.base = c.base;
    pen.ox = c.ox;
    pen.oy = c.oy;
    pen.scale = m.scale * c.text * pop;
    pen.body = c.body;
    pen.value = c.value;
    pen.display = c.display;
    const ImVec2 size = fn(pen, ImVec2(0.0f, 0.0f));
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    // A pop grows the module about its middle, not its corner.
    const float w = size.x * m.scale * c.text, h = size.y * m.scale * c.text;
    const hudlayout::Point at = hudlayout::Place(m, w, h);
    pen.x0 = at.x - (w * pop - w) * 0.5f;
    pen.y0 = at.y - (h * pop - h) * 0.5f;
    pen.list = c.list;
    pen.alpha = alpha * m.opacity;
    fn(pen, size);
}

// Kijuju Heat (the menus' look, the user's pick on the Menu Style Board, 2026-11-29): warm white, dust, the sun's orange.
constexpr ImU32 kHudWhite = IM_COL32(251, 238, 221, 255), kHudDim = IM_COL32(201, 167, 138, 235), kHudGold = IM_COL32(233, 193, 112, 255);
constexpr ImU32 kHudGood = IM_COL32(166, 212, 111, 255), kHudWarn = IM_COL32(242, 140, 110, 255), kHudRed = IM_COL32(226, 65, 44, 255);
constexpr ImU32 kHudAccent = IM_COL32(240, 138, 36, 255), kHudInk = IM_COL32(29, 15, 2, 255), kHudSlab = IM_COL32(28, 18, 11, 209);

// Wesker's style calls (style_call.h): the stage's calls, and the letter's slab with his word stamped on it (the user's pick
// on the preview, "stamp": as his voice starts the whole word lands, large and white to its own size and ink, clipped to the
// slab, which shakes; held, it folds back to the letter).
rmre5::stylecall::State g_styleCall;
ImU32 MixHudColour(ImU32 a, ImU32 b, float t) {
    const auto mix = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::lround(x + (y - x) * std::clamp(t, 0.0f, 1.0f))) << shift;
    };
    return mix(0) | mix(8) | mix(16) | mix(24);
}
void DrawStyleSlab(const HudPen& p, float x, char letter, ImU32 colour, const rmre5::stylecall::Reveal& r, bool calling) {
    const char first[2] = {letter, '\0'};
    const float firstW = HudPen::W(p.display, 34.0f, first);
    const float left = 23.0f - firstW * 0.5f;  // the letter's place in the slab, where the word starts too
    if (!r.active || !r.landed || !calling || g_styleCall.calling < 0 || g_styleCall.calling > 4) {
        p.Slab(x, 2.0f, x + 46.0f, 44.0f, colour, 8.0f);
        p.Text(p.display, 34.0f, x + left, 3.0f, kHudInk, first, 1.0f, false);
        return;
    }
    const std::string word(rmre5::stylecall::kWords[static_cast<std::size_t>(g_styleCall.calling)]);
    const float wordW = HudPen::W(p.display, 34.0f, word.c_str());
    const float full = std::max(46.0f, left + wordW + 16.0f);
    if (r.fold > 0.0f) {
        const float t = std::min(1.0f, r.fold), eased = 1.0f - (1.0f - t) * (1.0f - t);
        p.Slab(x, 2.0f, x + full + (46.0f - full) * eased, 44.0f, colour, 8.0f);
        p.Text(p.display, 34.0f, x + left, 3.0f, kHudInk, first, 1.0f, false);
        return;
    }
    const float sx = x + r.shakeX, sy = r.shakeY;
    p.Slab(sx, 2.0f + sy, sx + full, 44.0f + sy, colour, 8.0f);
    // The landing word, scaled about its middle and kept inside the slab.
    const float scale = rmre5::stylecall::StampScale(r.land);
    const float tx = sx + left + wordW * 0.5f * (1.0f - scale), ty = 3.0f + sy + 17.0f * (1.0f - scale);
    if (p.list) p.list->PushClipRect(p.P(sx, 2.0f + sy), p.P(sx + full, 44.0f + sy), true);
    p.Text(p.display, 34.0f * scale, tx, ty, MixHudColour(IM_COL32(255, 255, 255, 255), kHudInk, r.land), word.c_str(), 1.0f, false);
    if (p.list) p.list->PopClipRect();
}

// What changes at a moment the modules show for a while: the rank, the credits (per arena: g_panel resets with it).
struct HudMoments {
    int generation = -2, arena = -2;
    std::uint64_t epoch = 0;
    int phasePips = 0;
    int rankKey = -1;
    double rankAt = -100.0;
    std::int64_t credits = -1, creditsGain = 0;
    double creditsAt = -100.0;
    int gainSerial = -1;
    double gainAt = -100.0;
    std::int64_t gainShown = 0;
    double multShown = 1.0;
    std::string gainText;
} g_hudMoments;

// Each frame the HUD draws: a new arena starts the moments afresh; a rank that grew, credits that came in and the last
// kill's points are noted with their time.
HudMoments& UpdateHudMoments(const PanelReading& s, double now) {
    HudMoments& mo = g_hudMoments;
    if (mo.generation != g_panel.generation || mo.arena != g_panel.arena || mo.epoch != g_panel.epoch) {
        const int gainSerial = mo.gainSerial;
        mo = {};
        mo.generation = g_panel.generation;
        mo.arena = g_panel.arena;
        mo.epoch = g_panel.epoch;
        mo.gainSerial = gainSerial;
    }
    // The rank: its key grows with it (C 0 .. S 3, S+ 4); the badge shows when it grows.
    const int rankKey = s.rating ? 3 - static_cast<int>(*s.rating) + (s.plus ? 1 : 0) : -1;
    if (mo.rankKey >= 0 && rankKey > mo.rankKey) mo.rankAt = now;
    if (rankKey >= 0) mo.rankKey = rankKey;
    if (mo.credits >= 0 && s.credits > mo.credits) {
        mo.creditsGain = s.credits - mo.credits;
        mo.creditsAt = now;
    }
    mo.credits = s.credits;
    if (s.gainSerial != mo.gainSerial) {
        if (mo.gainSerial >= 0 && s.lastGain > 0) {
            mo.gainAt = now;
            mo.gainShown = s.lastGain;
            mo.multShown = s.chainMult * (1.0 + s.clean);
            char gain[48];
            std::snprintf(gain, sizeof(gain), "+%s  x%.1f", rm::score::FormatPoints(mo.gainShown).c_str(), mo.multShown);
            mo.gainText = gain;
        }
        mo.gainSerial = s.gainSerial;
    }
    return mo;
}

// The HUD's canvas this frame: the fitted 1280x720 play area, its fonts. False with no display yet.
bool HudCanvasNow(HudCanvas& c) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    c.base = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (c.base <= 0.0f) return false;
    c.list = ImGui::GetBackgroundDrawList();
    c.ox = (display.x - 1280.0f * c.base) * 0.5f;
    c.oy = (display.y - 720.0f * c.base) * 0.5f;
    c.text = ownhud::SizeScale(HudTextSize());
    c.body = ImGui::GetFont();
    c.value = overlay::MenuFont(16.0f * c.base);
    if (!c.value) c.value = c.body;
    c.display = overlay::DisplayFont(28.0f * c.base);
    if (!c.display) c.display = c.value;
    return true;
}

// The waiting Bonus Time card's strip under the one that runs.
constexpr float kNextStrip = 20.0f;

// Whether a mission's card is up: its order open, or its result for a moment.
bool MissionCardUp(const rm::MissionState& ms, double now) {
    return !ms.id.empty() && (ms.Open(now) || (ms.done && now - ms.done_at < 2.4) || (ms.failed && now - ms.failed_at < 1.9));
}

// A mission card in `m`: `seat`'s order on a style stage, or a normal arena's Bonus Time card (in the first; `label` its
// title). Split screen draws the Bonus Time card in each player's half (DrawSplitBonusCard), the same pulse for both.
// `hint`: whose taunt buttons it names (s.tauntHint; split screen's Bonus Time card draws seat 0's card on each half), -1 `seat`'s.
void DrawMissionCard(const HudCanvas& c, const hudlayout::Mission& m, const PanelReading& s, int seat, const char* label, double now,
                     int hint = -1) {
    const auto& view = s.missions[static_cast<std::size_t>(seat)];
    if (!view || view->state.id.empty()) return;
    const rm::MissionState& ms = view->state;
    const bool open = ms.Open(now);
    const double doneFor = now - ms.done_at, missedFor = now - ms.failed_at;
    const bool showDone = ms.done && doneFor < 2.4, showMissed = ms.failed && missedFor < 1.9;
    if (!MissionCardUp(ms, now)) return;
    // Its entrance (0.3 s) and its leaving (the last 0.4 s of a result).
    const float in = static_cast<float>(std::clamp((now - ms.started) / 0.3, 0.0, 1.0));
    const float out = showDone ? static_cast<float>(std::clamp((2.4 - doneFor) / 0.4, 0.0, 1.0))
                    : showMissed ? static_cast<float>(std::clamp((1.9 - missedFor) / 0.4, 0.0, 1.0)) : 1.0f;
    // A mark gained pulses.
    static std::array<int, 2> shownProgress{-1, -1};
    static std::array<double, 2> progressAt{-100.0, -100.0};
    static std::array<std::string, 2> shownId;
    if (shownId[static_cast<std::size_t>(seat)] != ms.id + std::to_string(ms.slot)) {
        shownId[static_cast<std::size_t>(seat)] = ms.id + std::to_string(ms.slot);
        shownProgress[static_cast<std::size_t>(seat)] = ms.progress;
    } else if (ms.progress > shownProgress[static_cast<std::size_t>(seat)]) {
        shownProgress[static_cast<std::size_t>(seat)] = ms.progress;
        progressAt[static_cast<std::size_t>(seat)] = now;
    }
    const double pulse = now - progressAt[static_cast<std::size_t>(seat)];
    const float flash = showDone && doneFor < 0.25 ? static_cast<float>(1.0 - doneFor / 0.25) : 0.0f;
    DrawHudModule(c, m, in * out, 1.0f, [&](const HudPen& p, ImVec2) {
        const float w = m.width, slide = (1.0f - in) * -10.0f;
        const float h = 74.0f;
        // Two players: the card that waits, on a strip under this one (the Hourglasses online workshop: "Next: Combo").
        const bool strip = s.bonusCard && !s.bonusNext.empty();
        if (strip) {
            p.Slab(8.0f, slide + h + 2.0f, w, slide + h + kNextStrip, kHudSlab, 5.0f);
            const float nw = p.Text(p.value, 11.0f, 18.0f, slide + h + 4.0f, kHudGold, "NEXT", 1.0f, false);
            p.Text(p.value, 11.0f, 18.0f + nw + 8.0f, slide + h + 4.0f, kHudWhite, s.bonusNext.c_str(), 1.0f, false);
        }
        p.Slab(0.0f, slide, w, slide + h, flash > 0.0f ? HudFade(kHudAccent, 0.35f + 0.65f * flash) : kHudSlab, 6.0f);
        p.Fill(6.0f, slide, w, slide + 3.0f, showMissed ? kHudRed : showDone ? kHudGood : kHudAccent);
        // ORDER, the player's, or BONUS TIME (`label`); the streak at the right.
        p.Text(p.value, 11.0f, 10.0f, slide + 6.0f, kHudGold, label, 1.0f, false);
        if (m.streak && ms.streak > 0) {
            char streak[24];
            std::snprintf(streak, sizeof(streak), "STREAK x%.2g", view->next_mult);
            const float sw = HudPen::W(p.value, 11.0f, streak);
            p.Text(p.value, 11.0f, w - 10.0f - sw, slide + 6.0f, kHudAccent, streak, 1.0f, false);
        }
        p.Text(p.display, 20.0f, 10.0f, slide + 18.0f, kHudWhite, ms.name.c_str());
        // A card that asks for a taunt names its buttons at the name's right (taunt_key.h: the keyboard's is the mod's T), where
        // it fits beside the name.
        if (const std::string& taunt = s.tauntHint[static_cast<std::size_t>(std::clamp(hint >= 0 ? hint : seat, 0, 1))];
            open && !taunt.empty()) {
            const float tw = HudPen::W(p.value, 11.0f, taunt.c_str());
            if (10.0f + HudPen::W(p.display, 20.0f, ms.name.c_str()) + 12.0f + tw <= w - 10.0f) {
                p.Text(p.value, 11.0f, w - 10.0f - tw, slide + 24.0f, kHudGold, taunt.c_str(), 1.0f, false);
            }
        }
        if (showDone || showMissed) {
            char result[40];
            if (s.bonusCard && !s.groupResult.empty()) std::snprintf(result, sizeof(result), "%s", s.groupResult.c_str());
            else if (showDone && s.bonusCard && s.bonusNaira > 0) std::snprintf(result, sizeof(result), "DONE  +%s  BETTER REWARD", rm::NairaText(s.bonusNaira).c_str());
            else if (showDone && s.bonusCard) std::snprintf(result, sizeof(result), "DONE  BETTER REWARD");
            else if (showDone) std::snprintf(result, sizeof(result), "DONE  +%lld", static_cast<long long>(ms.last_points));
            else std::snprintf(result, sizeof(result), "MISSED  %d OF %d", ms.progress, ms.target);
            p.Text(p.value, 15.0f, 10.0f, slide + 43.0f, showDone ? kHudGood : kHudWarn, result);
        } else {
            p.Text(p.value, 13.0f, 10.0f, slide + 43.0f, kHudDim, ms.text.c_str(), 1.0f, false);
        }
        // The marks (up to 8; more as a count), then the time left.
        const float py = slide + 60.0f;
        if (ms.target > 1 && ms.target <= 8) {
            const float pw = 16.0f, gap = 4.0f;
            for (int i = 0; i < ms.target; ++i) {
                const float x = 10.0f + i * (pw + gap);
                const bool lit = i < ms.progress;
                const bool newest = lit && i == ms.progress - 1 && pulse < 0.3;
                const float grow = newest ? static_cast<float>(1.5 * (0.3 - pulse)) : 0.0f;
                p.Slab(x - grow, py - grow, x + pw + grow, py + 6.0f + grow, lit ? (showMissed ? kHudWarn : kHudAccent) : IM_COL32(255, 255, 255, 46), 3.0f);
            }
        } else if (ms.target > 8) {
            char count[24];
            std::snprintf(count, sizeof(count), "%d / %d", ms.progress, ms.target);
            p.Text(p.value, 12.0f, 10.0f, py - 4.0f, kHudAccent, count, 1.0f, false);
        }
        if (open) {
            const double left = std::max(0.0, ms.ends - now), length = std::max(1.0, ms.ends - ms.started);
            const float bx = ms.target > 1 && ms.target <= 8 ? 10.0f + ms.target * 20.0f + 8.0f : 70.0f;
            const float share = static_cast<float>(std::clamp(left / length, 0.0, 1.0));
            p.Fill(bx, py + 1.0f, w - 10.0f, py + 5.0f, IM_COL32(255, 255, 255, 36), 2.0f);
            p.Fill(bx, py + 1.0f, bx + (w - 10.0f - bx) * share, py + 5.0f, left <= 5.0 ? kHudRed : kHudGold, 2.0f);
        }
        return ImVec2(w, strip ? h + kNextStrip : h);
    });
}

// Split screen's Bonus Time card (the user's run with a friend, 2026-12-05: "Clock challenges aren't implemented on Split
// Screen"; their log: "bonus time: player 2's card Marksman, '3 headshot kills', 25 s", run and missed, never shown, as the
// split screen's HUD drew only its strips). Both players' kills count, so each half shows it, at its top left (the game
// draws its counter at the top middle of each half and the mod its strips at the right), with whose pickup it pays.
void DrawSplitBonusCard(const PanelReading& s, double now) {
    if (!s.bonusCard || !s.missions[0]) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    char label[24];
    std::snprintf(label, sizeof(label), "BONUS TIME  P%d", std::clamp(s.bonusOwner, 0, 1) + 1);
    for (int half = 0; half < 2; ++half) {
        hudlayout::Mission m = g_hudLayout.mission;
        m.anchor = hudlayout::Anchor::TopLeft;
        m.x = 24.0f;
        m.y = half == 0 ? 18.0f : 378.0f;
        DrawMissionCard(c, m, s, 0, label, now, half);
    }
}

// A "?" stop's contract (contract_card.h; bug report 2026-12-11, "Betting Event has no follow up": "it would be cool to have a
// little challenge text just to know it's on"): CONTRACT and what it pays, what it asks, how far it is. Met it turns green,
// broken red (it flashes and pops as it turns); broken, it stays a little dimmer for the rest of the arena. Per arena, as
// HudMoments: its entrance and its last change.
struct ContractMoments {
    int generation = -2, arena = -2;
    std::uint64_t epoch = 0;
    double since = -100.0;
    contract::State state = contract::State::Open;
    double changedAt = -100.0;
} g_contractMoments;

// A stop's weapons rule (Wesker's Test, weapons_rule.h) on the same card: its name, the rule and its prize, the next flash
// grenade's clock (`seat`: whose, split screen's halves).
void DrawContractCard(const HudCanvas& c, const hudlayout::Contract& m, const PanelReading& s, double now, int seat = 0) {
    const auto& rule = s.ruleCards[static_cast<std::size_t>(std::clamp(seat, 0, 1))];
    if (!s.contract && !rule) return;
    const contract::Card card = s.contract ? contract::Live(*s.contract, s.contractMelee, s.contractHits) : *rule;
    std::string risk;
    if (s.contract && s.contract->kind == "no_hit" && InRogueOnlineMatch()) {
        const auto group = netprobe::CurrentGroup();
        if (!group.Pair() && group.localRunSeat>=0) {
            const auto units=OnlineGroupUnits(group,engine::LocalPlayer());
            for (int i=0;i<group.players;++i) {
                const auto hp=units[i]?engine::ReadHp(units[i]):std::nullopt;
                risk += "P"+std::to_string(i+1)+" "+(!hp || hp->max<=0 ? "--" : hp->hp<=re5::off::kPlayerDownAtHp ?
                     "DOWN" : std::to_string(static_cast<int>(100.0*hp->hp/hp->max))+"%")+"   ";
            }
        }
    }
    ContractMoments& mo = g_contractMoments;
    if (mo.generation != g_panel.generation || mo.arena != g_panel.arena || mo.epoch != g_panel.epoch) {
        mo = {};
        mo.generation = g_panel.generation;
        mo.arena = g_panel.arena;
        mo.epoch = g_panel.epoch;
        mo.since = now;
        mo.state = card.state;
    } else if (card.state != mo.state) {
        mo.state = card.state;
        mo.changedAt = now;
    }
    const float in = static_cast<float>(std::clamp((now - mo.since) / 0.3, 0.0, 1.0));
    const double changed = now - mo.changedAt;
    const float flash = changed < 0.35 ? static_cast<float>(1.0 - changed / 0.35) : 0.0f;
    const float pop = changed < 0.25 ? 1.0f + 0.08f * static_cast<float>(1.0 - changed / 0.25) : 1.0f;
    const bool met = card.state == contract::State::Met, broken = card.state == contract::State::Broken;
    const ImU32 tone = met ? kHudGood : broken ? kHudRed : kHudAccent;
    const float alpha = in * (broken && changed > 3.0 ? 0.65f : 1.0f);
    DrawHudModule(c, m, alpha, pop, [&](const HudPen& p, ImVec2) {
        const float w = m.width, h = risk.empty() ? 56.0f : 71.0f;
        p.Slab(0.0f, 0.0f, w, h, flash > 0.0f ? HudFade(tone, 0.3f + 0.6f * flash) : kHudSlab, 6.0f);
        p.Fill(6.0f, 0.0f, w, 3.0f, tone);
        // CONTRACT, and what it pays at the right.
        p.Text(p.value, 11.0f, 10.0f, 6.0f, kHudGold, card.head.c_str(), 1.0f, false);
        if (!card.pay.empty()) {
            const float pw = HudPen::W(p.value, 11.0f, card.pay.c_str());
            p.Text(p.value, 11.0f, w - 12.0f - pw, 6.0f, kHudAccent, card.pay.c_str(), 1.0f, false);
        }
        p.Text(p.display, 18.0f, 10.0f, 17.0f, kHudWhite, card.goal.c_str());
        // Where it stands; a melee contract's bar beside its count.
        const float sy = 38.0f;
        const float sw = p.Text(p.value, 12.0f, 10.0f, sy, met ? kHudGood : broken ? kHudWarn : kHudDim, card.status.c_str(), 1.0f, false);
        if (!risk.empty()) p.Text(p.value, 11.0f, 10.0f, 54.0f, tone, risk.c_str(), 1.0f, false);
        if (card.target > 0 && !met) {
            const float bx = 10.0f + sw + 10.0f, right = w - 14.0f;
            if (right - bx > 20.0f) {
                const float share = static_cast<float>(card.progress) / static_cast<float>(card.target);
                p.Fill(bx, sy + 5.0f, right, sy + 9.0f, IM_COL32(255, 255, 255, 36), 2.0f);
                p.Fill(bx, sy + 5.0f, bx + (right - bx) * share, sy + 9.0f, kHudAccent, 2.0f);
            }
        }
        return ImVec2(w, h);
    });
}

// Split screen's contract card: in each player's half under the Bonus Time card's place (DrawSplitBonusCard), both players'
// melee kills and hits counting (the run's own count). Never online: The Bounty Board is left out of online runs.
void DrawSplitContract(const PanelReading& s, double now) {
    if (!s.contract && !s.ruleCards[0] && !s.ruleCards[1]) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    for (int half = 0; half < 2; ++half) {
        hudlayout::Contract m = g_hudLayout.contract;
        m.anchor = hudlayout::Anchor::TopLeft;
        m.x = 24.0f;
        m.y = (half == 0 ? 102.0f : 462.0f) + (s.bonusCard && !s.bonusNext.empty() ? kNextStrip : 0.0f);
        DrawContractCard(c, m, s, now, half);
    }
}

// The Quartermaster's Bet (round_bet.h; the workshop's HUD: "Rounds kept 64 = 2,560 Naira"): THE BET and what a round pays,
// the rounds kept, what they are worth at the end and the drops that are off, in the contract card's place (one stop's
// changes an arena: never both). The count flashes as it drops (a round fired). Per arena, as the contract's moments.
struct BetMoments {
    int generation = -2, arena = -2;
    std::uint64_t epoch = 0;
    double since = -100.0;
    int rounds = -1;
    double changedAt = -100.0;
} g_betMoments;

void DrawBetCard(const HudCanvas& c, const hudlayout::Contract& m, const PanelReading& s, double now) {
    if (!s.bet) return;
    const roundbet::Card card = roundbet::Live(*s.bet, s.betRounds);
    BetMoments& mo = g_betMoments;
    if (mo.generation != g_panel.generation || mo.arena != g_panel.arena || mo.epoch != g_panel.epoch) {
        mo = {};
        mo.generation = g_panel.generation;
        mo.arena = g_panel.arena;
        mo.epoch = g_panel.epoch;
        mo.since = now;
        mo.rounds = card.rounds;
    } else if (card.rounds != mo.rounds) {
        mo.rounds = card.rounds;
        mo.changedAt = now;
    }
    const float in = static_cast<float>(std::clamp((now - mo.since) / 0.3, 0.0, 1.0));
    const double changed = now - mo.changedAt;
    const float flash = changed < 0.35 ? static_cast<float>(1.0 - changed / 0.35) : 0.0f;
    const bool empty = card.rounds == 0;
    const ImU32 tone = empty ? kHudRed : kHudAccent;
    DrawHudModule(c, m, in, 1.0f, [&](const HudPen& p, ImVec2) {
        const float w = m.width, h = 56.0f;
        p.Slab(0.0f, 0.0f, w, h, flash > 0.0f ? HudFade(tone, 0.15f + 0.35f * flash) : kHudSlab, 6.0f);
        p.Fill(6.0f, 0.0f, w, 3.0f, tone);
        p.Text(p.value, 11.0f, 10.0f, 6.0f, kHudGold, card.title.c_str(), 1.0f, false);
        if (!card.pay.empty()) {
            const float pw = HudPen::W(p.value, 11.0f, card.pay.c_str());
            p.Text(p.value, 11.0f, w - 12.0f - pw, 6.0f, kHudAccent, card.pay.c_str(), 1.0f, false);
        }
        p.Text(p.display, 18.0f, 10.0f, 17.0f, empty ? kHudWarn : kHudWhite, card.goal.c_str());
        p.Text(p.value, 12.0f, 10.0f, 38.0f, empty ? kHudWarn : kHudDim, card.status.c_str(), 1.0f, false);
        return ImVec2(w, h);
    });
}

// Split screen's bet card: in each player's half where the contract's would be (DrawSplitContract), the team's rounds.
void DrawSplitBet(const PanelReading& s, double now) {
    if (!s.bet) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    for (int half = 0; half < 2; ++half) {
        hudlayout::Contract m = g_hudLayout.contract;
        m.anchor = hudlayout::Anchor::TopLeft;
        m.x = 24.0f;
        m.y = half == 0 ? 102.0f : 462.0f;
        DrawBetCard(c, m, s, now);
    }
}

// ---- The curse card (curse_card.h; the Curse HUD Notification workshop, 2026-12-20) -------------------------------------------
// The user's picks: an arena that is the first fight of a curse (Ascension's when the run starts, a stop's at the next arena)
// opens with the card in the contract card's place (CURSED and where it came from, the name big, its text, a rust top edge, a
// bar running down its seconds); then it shrinks into a small CURSED tag that stays for the arena. Every other arena shows the
// tag alone. Online the partner's curses follow yours (PARTNER: ...). Per player and arena, as the contract's moments.
struct CurseMoments {
    int generation = -2, arena = -2;
    std::uint64_t epoch = 0;
    bool decided = false, card = false;
    double since = -100.0;
    double drawnAt = -100.0;  // the last frame it was drawn: the pause menu holds its time (nothing is drawn meanwhile)
};
std::array<CurseMoments, 2> g_curseMoments;
// The run whose curses each player's screen has shown this game session: a run continued from a save shows its card again.
std::array<std::string, 2> g_curseRunSeen;

std::string CurseNames(const std::vector<cursecard::Held>& v) {
    std::string out;
    for (const auto& c : v) out += (out.empty() ? "" : ", ") + c.name + (c.fresh ? " (new)" : "");
    return out.empty() ? std::string("none") : out;
}

// A one-line text's size brought down to fit `width` (a long name: DULL BLADES: MACHINE PISTOLS).
float CurseFit(ImFont* f, float size, const std::string& text, float width) {
    const float w = HudPen::W(f, size, text.c_str());
    return w > width && w > 0.0f ? size * width / w : size;
}

// Text wrapped to `width` (layout units); its height.
float CurseWrapped(const HudPen& p, ImFont* f, float size, float x, float y, float width, ImU32 colour, const std::string& text) {
    const ImVec2 sz = f->CalcTextSizeA(size, FLT_MAX, width, text.c_str());
    if (p.list) p.list->AddText(f, p.S(size), p.P(x, y), HudFade(colour, p.alpha), text.c_str(), nullptr, p.S(width));
    return sz.y;
}

// A curse that takes something for shooting, `kind` of it (Frailty's health, Empty Pockets' Naira): its tag blinks as it does.
bool CurseTakes(const cursecard::Held& curse, rm::EffectKind kind) {
    const rm::PerkDef* def = g->content->FindPerk(curse.id);
    return def != nullptr && std::any_of(def->effects.begin(), def->effects.end(), [&](const rm::EffectDef& e) { return e.kind == kind; });
}
constexpr ImU32 kHudBlood = IM_COL32(246, 84, 60, 255);  // the cost's number: kHudRed, brighter to read over the fight
constexpr ImU32 kHudHeal = IM_COL32(126, 226, 104, 255);  // G-Virus Surge's heals: the menus' green, brighter as the cost's

void DrawCurseCard(const HudCanvas& c, const hudlayout::Curse& m, const PanelReading& s, double now, int seat, int ascension) {
    if (!m.on) return;
    const std::size_t mine = static_cast<std::size_t>(std::clamp(seat, 0, 1));
    static const std::vector<cursecard::Held> kNone;
    const std::vector<cursecard::Held>& own = s.curses[mine];
    const std::vector<cursecard::Held>& partner = s.online ? s.curses[1 - mine] : kNone;
    if (!s.cursesKnown || (own.empty() && partner.empty())) return;
    CurseMoments& mo = g_curseMoments[mine];
    if (mo.generation != g_panel.generation || mo.arena != g_panel.arena || mo.epoch != g_panel.epoch) {
        mo = {};
        mo.generation = g_panel.generation;
        mo.arena = g_panel.arena;
        mo.epoch = g_panel.epoch;
    }
    // The pause menu or a screen over the arena draws nothing: the card's time waits for it.
    if (mo.decided && now - mo.drawnAt > 0.25) mo.since += now - mo.drawnAt;
    mo.drawnAt = now;
    const bool firstSeen = !s.curseRun.empty() && s.curseRun != g_curseRunSeen[mine];
    const bool card = cursecard::CardHere(own, partner, firstSeen);
    // Decided as the arena's first reading comes; a card the first two seconds learn of (online: the host's run read a moment
    // late) still opens.
    if (!mo.decided || (!mo.card && card && now - mo.since < 2.0)) {
        RM_LOGI("curse card: arena %d, %s: %s; yours: %s%s%s", g_panel.arena, s.split ? (mine == 0 ? "player 1" : "player 2") : "you",
                card ? "the card" : "the tag", CurseNames(own).c_str(), s.online ? "; your partner's: " : "",
                s.online ? CurseNames(partner).c_str() : "");
        mo.decided = true;
        if (card && !mo.card) PlayCueOnce(rm::soundmix::Cue::Curse, Now());  // CUES: a curse lands (its card opens)
        mo.card = card;
        mo.since = now;
        g_curseRunSeen[mine] = s.curseRun;
    }
    const cursecard::Look look = cursecard::At(now - mo.since, mo.card, m.seconds);
    const float w = m.width, textW = m.width - 20.0f;
    if (look.card > 0.0f) {
        DrawHudModule(c, m, look.card, 1.0f - 0.25f * look.shrink, [&](const HudPen& p, ImVec2 size) {
            // Drawing, DrawHudModule gives the measured size: the slab and its rust edge go under the text.
            if (size.y > 0.0f) {
                p.Slab(0.0f, 0.0f, w, size.y, kHudSlab, 6.0f);
                p.Fill(6.0f, 0.0f, w, 3.0f, kHudRed);
            }
            float y = 6.0f;
            bool first = true;
            for (const auto& curse : own) {
                if (!first) {
                    p.Fill(10.0f, y, w - 10.0f, y + 1.0f, IM_COL32(255, 255, 255, 40));
                    y += 6.0f;
                }
                first = false;
                // CURSED and where it came from, the name big, its text.
                p.Text(p.value, 11.0f, 10.0f, y, kHudGold, "CURSED", 1.0f, false);
                const std::string from = cursecard::From(curse, ascension);
                if (!from.empty()) p.Text(p.value, 11.0f, w - 12.0f - HudPen::W(p.value, 11.0f, from.c_str()), y, kHudWarn, from.c_str(), 1.0f, false);
                const std::string name = cursecard::Upper(curse.name);
                p.Text(p.display, CurseFit(p.display, 18.0f, name, textW), 10.0f, y + 11.0f, kHudWhite, name.c_str());
                // Split screen: what the shots cost, while the card is up (then beside the tag, below).
                if (s.split && CurseTakes(curse, rm::EffectKind::HealthPerDamage)) {
                    const cursetoll::Pop& toll = g_curseTolls[mine];
                    if (const float alpha = toll.At(now).alpha; alpha > 0.0f) {
                        const std::string cost = cursetoll::Text(toll.share);
                        p.Text(p.display, 15.0f, w - 12.0f - HudPen::W(p.display, 15.0f, cost.c_str()), y + 13.0f, kHudBlood, cost.c_str(), alpha);
                    }
                }
                y += 33.0f + CurseWrapped(p, p.value, 12.0f, 10.0f, y + 33.0f, textW, kHudDim, curse.text) + 6.0f;
            }
            // Online: the partner's, under yours (the quick pick: "PARTNER: DULL BLADES: SHOTGUNS, with its text").
            for (const auto& curse : partner) {
                if (!first) {
                    p.Fill(10.0f, y, w - 10.0f, y + 1.0f, IM_COL32(255, 255, 255, 40));
                    y += 6.0f;
                }
                first = false;
                const std::string head = "PARTNER: " + cursecard::Upper(curse.name);
                p.Text(p.display, CurseFit(p.display, 14.0f, head, textW), 10.0f, y, kHudDim, head.c_str());
                y += 18.0f + CurseWrapped(p, p.value, 11.0f, 10.0f, y + 18.0f, textW, kHudDim, curse.text) + 6.0f;
            }
            const float h = y + 4.0f;
            p.Fill(10.0f, h - 5.0f, 10.0f + (w - 20.0f) * look.timer, h - 3.0f, kHudRed, 1.0f);
            return ImVec2(w, h);
        });
    }
    if (look.tag > 0.0f) {
        DrawHudModule(c, m, look.tag, 1.0f, [&](const HudPen& p, ImVec2) {
            float y = 0.0f, most = 0.0f;
            // `blink`: red through the tag as the curse takes something; `cost`: split screen's number, beside it.
            const auto row = [&](const char* label, ImU32 labelColour, const std::string& name, ImU32 nameColour, float blink = 0.0f,
                                 const std::string& cost = {}, float costAlpha = 0.0f) {
                const float lw = HudPen::W(p.value, 11.0f, label), nw = HudPen::W(p.value, 12.0f, name.c_str());
                float rw = 8.0f + lw + 6.0f + nw + 12.0f;
                p.Slab(0.0f, y, rw, y + 18.0f, kHudSlab, 4.0f);
                if (blink > 0.0f) {
                    p.Slab(0.0f, y, rw, y + 18.0f, IM_COL32(226, 65, 44, static_cast<int>(190.0f * blink)), 4.0f);
                    labelColour = blink > 0.5f ? kHudWhite : labelColour;
                }
                p.Text(p.value, 11.0f, 8.0f, y + 3.0f, labelColour, label, 1.0f, false);
                p.Text(p.value, 12.0f, 8.0f + lw + 6.0f, y + 2.0f, nameColour, name.c_str(), 1.0f, false);
                if (!cost.empty() && costAlpha > 0.0f) rw += 8.0f + p.Text(p.display, 15.0f, rw + 4.0f, y, kHudBlood, cost.c_str(), costAlpha);
                most = std::max(most, rw);
                y += 21.0f;
            };
            const cursetoll::Pop& toll = g_curseTolls[mine];
            for (const auto& curse : own) {
                const bool health = CurseTakes(curse, rm::EffectKind::HealthPerDamage);
                const bool takes = health || CurseTakes(curse, rm::EffectKind::SuppliesPerDamage);
                const float costAlpha = health && s.split ? toll.At(now).alpha : 0.0f;
                row("CURSED", kHudRed, cursecard::Upper(curse.name), kHudWhite, takes ? toll.Blink(now) : 0.0f,
                    costAlpha > 0.0f ? cursetoll::Text(toll.share) : std::string(), costAlpha);
            }
            for (const auto& curse : partner) row("PARTNER", kHudDim, cursecard::Upper(curse.name), kHudDim);
            return ImVec2(most, y - 3.0f);
        });
    }
}

// Split screen's curse cards: each player's own in their half, under the contract's (or the bet's) when one shows.
void DrawSplitCurse(const PanelReading& s, double now) {
    if (!s.cursesKnown || (s.curses[0].empty() && s.curses[1].empty())) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    const int ascension = g->run->HasActiveRun() ? g->run->RunAscension() : 0;
    const hudlayout::Contract& contractModule = g_hudLayout.contract;
    const float under = 56.0f * contractModule.scale * c.text + 8.0f;
    for (int half = 0; half < 2; ++half) {
        hudlayout::Curse m = g_hudLayout.curse;
        m.anchor = hudlayout::Anchor::TopLeft;
        m.x = 24.0f;
        // Under the Bonus Time card's waiting strip, and under the contract's (or the bet's) card when one shows.
        m.y = (half == 0 ? 102.0f : 462.0f) + (s.bonusCard && !s.bonusNext.empty() ? kNextStrip : 0.0f);
        if (contractModule.on && (s.contract || s.ruleCards[static_cast<std::size_t>(half)] || s.bet)) m.y += under;
        DrawCurseCard(c, m, s, now, half, ascension);
    }
}

// ---- The chest card (loot_cards.h; the QoL Ideas workshop, 2026-12-14) -------------------------------------------------------
// Each player's cards at the top middle (the HUD layout's "loot"): the newest whole, a square for each thing with its picture,
// its count in the corner and its name under it; the older ones a line each under it. Split screen: each player's in their own
// half. A style stage: under its mission card. Not while a menu is up (DrawInfoPanel).
ImU32 LootColour(std::uint32_t argb, ImU32 plain) {
    if (argb == 0) return plain;
    return IM_COL32((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, 255);
}

// One thing's picture in a square (`x`, `y` its corner, `sq` its side): the game's picture, a named gun's own, the Naira sign
// or the mod's icon; false when it has none.
void DrawLootPicture(const HudPen& p, IDirect3DDevice9* device, const lootcard::Part& part, float x, float y, float sq) {
    if (!p.list) return;
    const ImU32 white = HudFade(IM_COL32(255, 255, 255, 255), p.alpha);
    gunlooks::MenuPicture pic;
    if (device && ((!part.named.empty() && gunlooks::MenuPictureOfNamed(device, part.named, pic)) ||
                   (part.item != 0 && gunlooks::MenuPictureOf(device, part.item, pic)))) {
        p.list->AddImage(static_cast<ImTextureID>(pic.texture), p.P(x + 1.0f, y + 1.0f), p.P(x + sq - 1.0f, y + sq - 1.0f),
                         ImVec2(pic.u0, pic.v0), ImVec2(pic.u1, pic.v1), white);
    } else if (part.naira) {
        const char* sign = "\xE2\x82\xA6";
        const float size = sq * 0.62f, w = HudPen::W(p.display, size, sign);
        p.Text(p.display, size, x + (sq - w) * 0.5f, y + sq * 0.14f, kHudGold, sign);
    } else if (!part.icon.empty() && device) {
        if (const auto tex = icons::Texture(device, part.icon)) {
            const float in = sq * 0.18f;
            p.list->AddImage(static_cast<ImTextureID>(tex), p.P(x + in, y + in), p.P(x + sq - in, y + sq - in), ImVec2(0, 0), ImVec2(1, 1),
                             HudFade(part.crossed ? IM_COL32(200, 190, 180, 200) : kHudWhite, p.alpha));
        }
    }
    if (part.crossed) p.list->AddLine(p.P(x + sq * 0.16f, y + sq * 0.84f), p.P(x + sq * 0.84f, y + sq * 0.16f), HudFade(kHudRed, p.alpha), p.S(3.0f));
}

// The newest card, whole: its title and note, then its squares. Its size, measured when the pen has no list.
ImVec2 DrawLootCard(const HudPen& p, IDirect3DDevice9* device, const lootcard::Card& card, float top) {
    constexpr float kPad = 8.0f, kSquare = 40.0f, kGap = 8.0f, kTitle = 15.0f, kNote = 10.5f, kName = 10.5f;
    std::vector<float> widths;
    float parts = 0.0f;
    for (const lootcard::Part& part : card.parts) {
        const float w = std::max(kSquare, std::min(120.0f, HudPen::W(p.value, kName, part.name.c_str())));
        widths.push_back(w);
        parts += w + (parts > 0.0f ? kGap : 0.0f);
    }
    const float titleW = HudPen::W(p.display, kTitle, card.title.c_str());
    const float noteW = card.note.empty() ? 0.0f : HudPen::W(p.value, kNote, card.note.c_str());
    const float w = std::max({parts, titleW + (noteW > 0.0f ? 18.0f + noteW : 0.0f), 150.0f}) + kPad * 2.0f + 6.0f;
    const float h = kPad + 19.0f + (card.parts.empty() ? 0.0f : kSquare + 4.0f + kName + 2.0f) + kPad;
    if (!p.list) return ImVec2(w, h);
    const bool bad = card.kind == lootcard::Kind::Locked;
    p.Slab(0.0f, top, w, top + h, kHudSlab, 6.0f);
    p.Fill(6.0f, top, w, top + 3.0f, bad ? kHudRed : card.kind == lootcard::Kind::Chest ? kHudAccent : kHudGood);
    p.Text(p.display, kTitle, kPad + 4.0f, top + kPad - 1.0f, bad ? kHudWarn : kHudWhite, card.title.c_str());
    if (noteW > 0.0f) p.Text(p.value, kNote, w - kPad - 6.0f - noteW, top + kPad + 3.0f, bad ? kHudWarn : kHudGold, card.note.c_str(), 1.0f, false);
    float x = (w - parts) * 0.5f;
    const float y = top + kPad + 19.0f;
    for (std::size_t i = 0; i < card.parts.size(); ++i) {
        const lootcard::Part& part = card.parts[i];
        const float cw = widths[i], sx = x + (cw - kSquare) * 0.5f;
        const ImU32 frame = LootColour(part.argb, IM_COL32(233, 193, 112, 90));
        p.Fill(sx, y, sx + kSquare, y + kSquare, IM_COL32(33, 21, 13, 235));
        DrawLootPicture(p, device, part, sx, y, kSquare);
        p.Frame(sx, y, sx + kSquare, y + kSquare, frame);
        if (part.argb != 0) p.Frame(sx + 1.0f, y + 1.0f, sx + kSquare - 1.0f, y + kSquare - 1.0f, frame);
        if (!part.tag.empty()) {
            const float tw = HudPen::W(p.value, 8.0f, part.tag.c_str());
            p.Fill(sx, y, sx + kSquare, y + 10.0f, frame);
            p.Text(p.value, 8.0f, sx + (kSquare - tw) * 0.5f, y + 0.5f, kHudInk, part.tag.c_str(), 1.0f, false);
        }
        if (!part.count.empty()) {
            const float cw2 = HudPen::W(p.display, 13.0f, part.count.c_str());
            p.Text(p.display, 13.0f, sx + kSquare - cw2 - 2.0f, y + kSquare - 16.0f, kHudWhite, part.count.c_str());
        }
        const float nw = std::min(cw, HudPen::W(p.value, kName, part.name.c_str()));
        p.Text(p.value, kName, x + (cw - nw) * 0.5f, y + kSquare + 3.0f, part.naira ? kHudGold : part.crossed ? kHudWarn : kHudWhite,
               part.name.c_str());
        x += cw + kGap;
    }
    return ImVec2(w, h);
}

// An older card: a line, its first thing's picture, its title and what it held.
ImVec2 DrawLootLine(const HudPen& p, IDirect3DDevice9* device, const lootcard::Card& card, float top, float width) {
    constexpr float kH = lootcard::kLineHeight, kSquare = 18.0f, kSize = 11.0f;
    std::string text = card.title;
    for (const lootcard::Part& part : card.parts) text += "   " + part.name + (part.count.empty() ? "" : " " + part.count);
    const float textW = HudPen::W(p.value, kSize, text.c_str());
    const float w = std::max(width, 6.0f + kSquare + 8.0f + textW + 12.0f);
    if (!p.list) return ImVec2(w, kH);
    p.Slab(0.0f, top, w, top + kH, HudFade(kHudSlab, 0.85f), 4.0f);
    if (!card.parts.empty()) DrawLootPicture(p, device, card.parts.front(), 8.0f, top + 2.0f, kSquare);
    p.Text(p.value, kSize, 8.0f + kSquare + 8.0f, top + 4.0f, card.kind == lootcard::Kind::Locked ? kHudWarn : kHudDim, text.c_str(), 1.0f, false);
    return ImVec2(w, kH);
}

// The game's tick puts cards here (PushLoot, mod.cpp); drawn and dropped here. Solo and online: the first stack, the player's
// own; split screen: each player's in their half.
void DrawLootCards(const PanelReading& s, double now) {
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    IDirect3DDevice9* device = overlay::FrameDevice();
    for (int seat = 0; seat < (s.split ? 2 : 1); ++seat) {
        lootcard::Stack& stack = g_loot[static_cast<std::size_t>(seat)];
        stack.Drop(now);
        const auto& cards = stack.Cards();
        if (cards.empty()) continue;
        hudlayout::Module m = g_hudLayout.loot;
        if (s.split) {
            // Each player's half (360 high): at its top middle, a little smaller.
            m.anchor = hudlayout::Anchor::TopCenter;
            m.x = 0.0f;
            m.y = 8.0f + 360.0f * static_cast<float>(seat);
            m.scale *= 0.8f;
        } else if (s.styleOn) {
            m.y = std::max(m.y, g_hudLayout.mission.y + 82.0f);  // a style stage's clock and mission card hold the top
        } else if (m.anchor == hudlayout::Anchor::TopCenter) {
            m.y = UnderCounter(m.y);  // under the mod's own counter, and under a Bonus Time card there
            const hudlayout::Mission& mission = g_hudLayout.mission;
            if (s.bonusCard && s.missions[0] && mission.on && mission.anchor == m.anchor && MissionCardUp(s.missions[0]->state, now))
                m.y = std::max(m.y, UnderCounter(mission.y) + (s.bonusNext.empty() ? 80.0f : 80.0f + kNextStrip) * mission.scale * c.text);
        }
        // A boss's bar under them: the older cards that would reach it wait unseen (the counter has pushed them down).
        const bool bossBar = !s.split && g_hudLayout.boss.on && g_hudLayout.boss.anchor == m.anchor &&
                             (s.champion || g->boss.unit || NightmareBars().second);
        const float room = bossBar ? (g_hudLayout.boss.y - 4.0f - m.y) / (m.scale * c.text) : 1.0e6f;
        const float slide = (1.0f - lootcard::In(cards.front(), now)) * -10.0f;
        DrawHudModule(c, m, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
            HudPen first = p;
            first.alpha = p.alpha * lootcard::Alpha(cards.front(), now);
            const ImVec2 whole = DrawLootCard(first, device, cards.front(), slide);
            float y = whole.y + 4.0f, w = whole.x;
            for (std::size_t i = 1; i < cards.size() && y + lootcard::kLineHeight <= room; ++i) {
                HudPen line = p;
                line.alpha = p.alpha * lootcard::Alpha(cards[i], now) * 0.9f;
                const ImVec2 size = DrawLootLine(line, device, cards[i], y, whole.x);
                w = std::max(w, size.x);
                y += size.y + 4.0f;
            }
            return ImVec2(w, y - 4.0f);
        });
    }
}

void DrawHudModules(const PanelReading& s, double now) {
    const hudlayout::Layout& L = g_hudLayout;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    IDirect3DDevice9* device = overlay::FrameDevice();
    const PanelSeatReading& own = s.seats[static_cast<std::size_t>(s.owner)];
    HudMoments& mo = UpdateHudMoments(s, now);

    // ---- the strip: arena, arena time and its par, Naira, keys ----
    std::string arena;
    if (s.online) {
        // The run length the host published with its lobby (M11b B1), read once a second; endless shows the number only.
        static double lengthReadAt = -10.0;
        static std::optional<int> runArenas;
        if (now - lengthReadAt > 1.0) {
            lengthReadAt = now;
            runArenas = online_sessions::HostLobbyRunArenas();
        }
        if (g->onlineWave.arenaNumber > 0) {
            arena = std::to_string(g->onlineWave.arenaNumber);
            if (runArenas && *runArenas > 0) arena += " / " + std::to_string(*runArenas);
        }
    } else if (g->run->HasActiveRun()) {
        arena = std::to_string(g->run->state().arena_index);
        if (!g->run->EndlessRun()) arena += " / " + std::to_string(g->run->state().arena_count);
    }
    // Ascension (rm/ascension.h): the run's level after the arena; online the host's, from its lobby (read once a second).
    int ascension = 0;
    if (s.online) {
        static double ascensionReadAt = -10.0;
        static int hostAscension = 0;
        if (now - ascensionReadAt > 1.0) {
            ascensionReadAt = now;
            hostAscension = online_sessions::HostLobbyAscension();
        }
        ascension = hostAscension;
    } else if (g->run->HasActiveRun()) {
        ascension = g->run->RunAscension();
    }
    const std::string ascensionText = ascension > 0 ? std::to_string(ascension) : std::string();
    // A style stage (rm/style.h): the clock counts its time down, red in its last ten seconds; the bar is the time left.
    const bool overPar = s.styleOn ? s.styleLeft <= 10.0 : s.par > 0 && s.elapsed > s.par;
    const float parShare = s.styleOn ? (s.styleSeconds > 0 ? static_cast<float>(std::clamp(s.styleLeft / s.styleSeconds, 0.0, 1.0)) : -1.0f)
                           : s.par > 0 ? static_cast<float>(std::min(1.0, s.elapsed / s.par))
                                       : -1.0f;
    // Quiet (the Custom UI workshop): the time only as the par runs out; a style stage's own clock has it.
    const bool clockShows = !L.quiet || (s.styleOn ? !(L.style.on && L.style.clock) : ownhud::ClockShows(s.elapsed, s.par));
    // The Naira as it rolls to a new sum (the Refine the HUD workshop, r-motion "subtle": numbers roll).
    static std::array<ownhud::Roller, 2> nairaRolls;
    ownhud::Roller& nairaRoll = nairaRolls[static_cast<std::size_t>(std::clamp(s.owner, 0, 1))];
    nairaRoll.See(0, static_cast<double>(s.supplies), now);
    const std::string clock = Clock(s.styleOn ? s.styleLeft : s.elapsed), naira = rm::NairaText(std::llround(nairaRoll.Value(now))),
                      keyCount = std::to_string(s.keys);
    const auto keyTex = device ? icons::Texture(device, "key") : 0;
    DrawHudModule(c, L.strip, 1.0f, 1.0f, [&](const HudPen& p, ImVec2 size) {
        const hudlayout::Strip& m = L.strip;
        const float fs = 18.0f, padX = 14.0f, padY = 7.0f, gap = 12.0f, h = 34.0f;
        if (m.box && size.x > 0.0f) {
            p.Slab(0, 0, size.x, h, kHudSlab, 9.0f);
            p.Slab(0, 0, 14.0f, h, kHudAccent, 9.0f);
        }
        float x = padX + 6.0f;
        bool first = true;
        const auto next = [&] {
            if (!first) {
                p.Fill(x + gap, padY + 2.0f, x + gap + 1.0f, padY + 18.0f, IM_COL32(106, 68, 48, 255));
                x += gap * 2.0f + 1.0f;
            }
            first = false;
        };
        if (m.arena && !arena.empty()) {
            next();
            x += p.Text(p.value, fs, x, padY, kHudDim, s.styleOn ? "STAGE" : "ARENA") + 6.0f;
            x += p.Text(p.value, fs, x, padY, kHudWhite, arena.c_str());
        }
        if (m.ascension && !ascensionText.empty()) {
            next();
            x += p.Text(p.value, fs, x, padY, kHudDim, "ASC") + 6.0f;
            x += p.Text(p.value, fs, x, padY, IM_COL32(222, 92, 62, 255), ascensionText.c_str());
        }
        if (m.time && clockShows) {
            next();
            const ImU32 col = overPar ? kHudWarn : kHudWhite;
            const float w = p.Text(p.value, fs, x, padY - 1.0f, col, clock.c_str());
            if (m.par && parShare >= 0.0f) {
                p.Fill(x, padY + 20.0f, x + w, padY + 22.0f, IM_COL32(255, 255, 255, 36));
                p.Fill(x, padY + 20.0f, x + w * parShare, padY + 22.0f, col);
            }
            x += w;
        }
        if (m.naira) {
            next();
            x += p.Text(p.value, fs, x, padY, kHudGold, naira.c_str());
        }
        if (m.keys && own.needsKeys) {
            next();
            if (keyTex && p.list) {
                p.list->AddImage(static_cast<ImTextureID>(keyTex), p.P(x, padY + 1.0f), p.P(x + 16.0f, padY + 17.0f), ImVec2(0, 0), ImVec2(1, 1),
                                 HudFade(IM_COL32(255, 255, 255, 235), p.alpha));
            }
            x += 21.0f;
            x += p.Text(p.value, fs, x, padY, s.keys > 0 ? kHudGold : kHudDim, keyCount.c_str());
        }
        return first ? ImVec2(0, 0) : ImVec2(x + padX + 6.0f, h);
    });

    // ---- the score line: score, the last kill's points, the chain and the clean streak ----
    auto& stats = g_panel.seats[static_cast<std::size_t>(s.owner)];
    const double chainSeconds = PanelChainSeconds(s.owner);  // Lazy Killer's 6 s
    if (now - stats.lastKillAt > chainSeconds) stats.chain = 0;
    const int chain = own.offense ? own.offense->chain : s.scoreChain;
    const float chainLeft = own.offense ? own.chainShare
                                        : static_cast<float>(std::clamp(1.0 - (now - stats.lastKillAt) / chainSeconds, 0.0, 1.0));
    static std::array<ownhud::Roller, 2> scoreRolls;  // the score rolls as the Naira does
    ownhud::Roller& scoreRoll = scoreRolls[static_cast<std::size_t>(std::clamp(s.owner, 0, 1))];
    scoreRoll.See(0, static_cast<double>(s.score), now);
    const std::string score = rm::score::FormatPoints(std::llround(scoreRoll.Value(now)));
    char chainText[32], cleanText[32];
    std::snprintf(chainText, sizeof(chainText), "CHAIN x%d", chain);
    std::snprintf(cleanText, sizeof(cleanText), "CLEAN +%d%%", static_cast<int>(std::lround(s.clean * 100.0)));
    const float gainAlpha = static_cast<float>(std::clamp(1.0 - (now - mo.gainAt) / 1.8, 0.0, 1.0));
    // Quiet: the score comes with a new rank, as long as its badge.
    const float scoreAlpha = L.quiet ? hudlayout::FadeAfter(mo.rankAt, now, L.rank.seconds) : 1.0f;
    if (s.scoreOn) {
        DrawHudModule(c, L.score, scoreAlpha, 1.0f, [&](const HudPen& p, ImVec2) {
            const hudlayout::Score& m = L.score;
            float x = p.Text(p.body, 12.0f, 0.0f, 11.0f, kHudDim, "SCORE", 1.0f, false) + 10.0f;
            x += p.Text(p.display, 26.0f, x, -2.0f, kHudWhite, score.c_str());
            if (m.gain && !mo.gainText.empty()) {
                x += 10.0f;
                x += p.Text(p.value, 16.0f, x, 6.0f, kHudGood, mo.gainText.c_str(), gainAlpha);
            }
            const auto chip = [&](const char* text, ImU32 col, float bar) {
                x += 10.0f;
                const float w = HudPen::W(p.value, 14.0f, text) + 12.0f;
                p.Frame(x, 5.0f, x + w, 25.0f, HudFade(col, 0.7f));
                p.Text(p.value, 14.0f, x + 6.0f, 7.0f, col, text, 1.0f, false);
                if (bar >= 0.0f) {
                    p.Fill(x, 27.0f, x + w, 29.0f, HudFade(col, 0.25f));
                    p.Fill(x, 27.0f, x + w * std::clamp(bar, 0.0f, 1.0f), 29.0f, col);
                }
                x += w;
            };
            if (m.chain && chain >= 2) chip(chainText, kHudGold, chainLeft);
            if (m.clean && s.clean > 0.0) chip(cleanText, kHudGood, -1.0f);
            return ImVec2(x, 30.0f);
        });
    }

    // ---- the next rank: a thin bar from the last mark to the next, and what it still takes ----
    if (s.scoreOn) {
        const auto& marks = s.styleOn ? g->content->economy().style.marks : g->content->economy().rating.score.marks;
        const double from = s.scoreMarks > 0 ? static_cast<double>(s.scorePar) * marks[static_cast<std::size_t>(s.scoreMarks - 1)] : 0.0;
        const float share = s.scoreNext && static_cast<double>(*s.scoreNext) > from
            ? static_cast<float>(std::clamp((static_cast<double>(s.score) - from) / (static_cast<double>(*s.scoreNext) - from), 0.0, 1.0)) : 1.0f;
        const std::string text = s.scoreNext ? "next " + rm::score::MarkLetter(s.scoreMarks + 1) + " - " +
                                                   rm::score::FormatPoints(std::max<std::int64_t>(0, *s.scoreNext - s.score)) + " to go"
                                             : std::string("S+ reached");
        DrawHudModule(c, L.next, scoreAlpha, 1.0f, [&](const HudPen& p, ImVec2) {
            const float w = L.next.width;
            p.Fill(0.0f, 6.0f, w, 9.0f, IM_COL32(255, 255, 255, 31), 1.5f);
            p.Fill(0.0f, 6.0f, w * share, 9.0f, kHudGold, 1.5f);
            float x = w;
            if (L.next.text) x += 10.0f + p.Text(p.body, 11.0f, w + 10.0f, 0.0f, kHudDim, text.c_str(), 1.0f, false);
            return ImVec2(x, 15.0f);
        });
    }

    // ---- the kills line: kills, damage, damage a second, damage taken ----
    {
        while (!stats.recent.empty() && now - stats.recent.front().first > kDpsWindow) stats.recent.pop_front();
        double windowDamage = 0.0;
        for (const auto& hit : stats.recent) windowDamage += hit.second;
        const auto dealt = own.offense ? own.offense->damageDealt : std::llround(stats.dealt);
        if (own.offense) windowDamage = own.offense->recentDamage;
        const std::string kills = std::to_string(own.kills), damage = rm::score::FormatPoints(dealt);
        const std::string dps = std::to_string(std::llround(windowDamage / kDpsWindow)) + "/s";
        const std::string taken = own.taken > 0 ? std::to_string(std::llround(own.taken)) + " TAKEN" : std::string("NO HIT");
        DrawHudModule(c, L.details, L.quiet ? 0.0f : 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {  // quiet: the RUN card has it
            const hudlayout::Details& m = L.details;
            const float fs = 14.0f;
            float x = 0.0f;
            bool any = false;
            const auto gap = [&] { if (any) x += 14.0f; any = true; };
            if (m.kills) {
                gap();
                x += p.Text(p.value, fs, x, 0.0f, kHudWhite, kills.c_str()) + 4.0f;
                x += p.Text(p.value, fs, x, 0.0f, kHudDim, s.online ? "MY KILLS" : "KILLS");
            }
            if (m.damage) {
                gap();
                x += p.Text(p.value, fs, x, 0.0f, kHudWhite, damage.c_str()) + 4.0f;
                x += p.Text(p.value, fs, x, 0.0f, kHudDim, "DMG");
            }
            if (m.dps) {
                gap();
                x += p.Text(p.value, fs, x, 0.0f, IM_COL32(125, 132, 123, 255), dps.c_str());
            }
            if (m.taken) {
                gap();
                x += p.Text(p.value, fs, x, 0.0f, own.taken > 0 ? kHudWarn : kHudGood, taken.c_str());
            }
            return any ? ImVec2(x, 19.0f) : ImVec2(0, 0);
        });
    }

    // ---- the credits pop: a while after credits come in ----
    {
        const std::string text = "+" + std::to_string(mo.creditsGain) + (mo.creditsGain == 1 ? " CREDIT" : " CREDITS");
        DrawHudModule(c, L.credits, hudlayout::FadeAfter(mo.creditsAt, now, L.credits.seconds), 1.0f, [&](const HudPen& p, ImVec2) {
            const float w = HudPen::W(p.value, 14.0f, text.c_str()) + 18.0f;
            p.Slab(0.0f, 0.0f, w, 22.0f, IM_COL32(233, 193, 112, 48), 5.0f);
            p.Text(p.value, 14.0f, 9.0f, 3.0f, kHudGold, text.c_str(), 1.0f, false);
            return ImVec2(w, 22.0f);
        });
    }

    // ---- now playing: the album song an arena plays, for a few seconds as it begins (the Rogue soundtracks). The user's
    // idea on the Music Overlaps workshop (2026-12-07): "it should also include the album cover and be like [name of the
    // song] bigger then next line "from [album name] and last line by [author]". ----
    // A long title at the bottom centre can cover the item name on either side.
    if (g->arenaBeganAt >= 0.0 && g_pickupSide == pickuphud::Side::None) {
        std::optional<music::AlbumPlaying> song;
        {
            std::lock_guard lock(g_nowPlayingMutex);
            song = g_nowPlaying;
        }
        if (song) {
            const std::string title = metamenus::Caps(Plain(song->title));
            const std::string from = "from " + Plain(song->album);
            const std::string by = song->composer.empty() ? std::string() : "by " + Plain(song->composer);
            const rm::music::Album* album = g->albums.Find(song->albumId);
            const auto coverTex = device && album != nullptr && !album->cover.empty() ? icons::Texture(device, metamenus::AlbumIcon(*album)) : 0;
            DrawHudModule(c, L.nowplaying, hudlayout::FadeAfter(g->arenaBeganAt, now, L.nowplaying.seconds), 1.0f, [&](const HudPen& p, ImVec2) {
                constexpr float kPad = 8.0f, kCover = 58.0f, kH = kCover + 2.0f * kPad;
                const float tx = kPad + kCover + 12.0f;
                const float textW = std::max({HudPen::W(p.value, 21.0f, title.c_str()), HudPen::W(p.value, 13.0f, from.c_str()),
                                              by.empty() ? 0.0f : HudPen::W(p.value, 13.0f, by.c_str())});
                const float w = tx + textW + 16.0f;
                p.Slab(0.0f, 0.0f, w, kH, IM_COL32(24, 17, 10, 210), 8.0f);
                if (coverTex && p.list) {
                    p.list->AddImage(static_cast<ImTextureID>(coverTex), p.P(kPad, kPad), p.P(kPad + kCover, kPad + kCover), ImVec2(0, 0), ImVec2(1, 1),
                                     HudFade(IM_COL32(255, 255, 255, 255), p.alpha));
                    p.list->AddRect(p.P(kPad, kPad), p.P(kPad + kCover, kPad + kCover), HudFade(IM_COL32(233, 193, 112, 90), p.alpha), 0.0f, 0,
                                    std::max(1.0f, p.S(1.0f)));
                } else {
                    // No cover: a gold note on the album's square.
                    p.Fill(kPad, kPad, kPad + kCover, kPad + kCover, IM_COL32(58, 40, 24, 230));
                    if (p.list) {
                        const ImU32 gold = HudFade(kHudGold, p.alpha);
                        const float cx = kPad + kCover * 0.5f, cy = kPad + kCover * 0.5f;
                        p.list->AddCircleFilled(p.P(cx - 4.0f, cy + 9.0f), p.S(7.0f), gold);
                        p.list->AddLine(p.P(cx + 2.5f, cy + 9.0f), p.P(cx + 2.5f, cy - 16.0f), gold, std::max(1.0f, p.S(3.0f)));
                        p.list->AddLine(p.P(cx + 2.5f, cy - 16.0f), p.P(cx + 12.0f, cy - 10.0f), gold, std::max(1.0f, p.S(3.0f)));
                    }
                }
                const float top = by.empty() ? kPad + 8.0f : kPad - 1.0f;
                p.Text(p.value, 21.0f, tx, top, kHudGold, title.c_str());
                p.Text(p.value, 13.0f, tx, top + 27.0f, IM_COL32(232, 222, 202, 240), from.c_str());
                if (!by.empty()) p.Text(p.value, 13.0f, tx, top + 45.0f, IM_COL32(201, 167, 138, 230), by.c_str());
                return ImVec2(w, kH);
            });
        }
    }

    // ---- the rank badge: on a new rank for a while, or always ----
    if (s.rating) {
        const char* letter = s.plus ? "S+" : RatingLetter(*s.rating);
        const ImU32 rc = RatingColour(*s.rating);
        float share = 1.0f;
        if (s.scoreOn && s.scoreNext) {
            const auto& marks = s.styleOn ? g->content->economy().style.marks : g->content->economy().rating.score.marks;
            const double from = s.scoreMarks > 0 ? static_cast<double>(s.scorePar) * marks[static_cast<std::size_t>(s.scoreMarks - 1)] : 0.0;
            if (static_cast<double>(*s.scoreNext) > from)
                share = static_cast<float>(std::clamp((static_cast<double>(s.score) - from) / (static_cast<double>(*s.scoreNext) - from), 0.0, 1.0));
        }
        const float alpha = L.rank.always ? 1.0f : hudlayout::FadeAfter(mo.rankAt, now, L.rank.seconds);
        const float pop = !L.rank.always && now - mo.rankAt >= 0.0 && now - mo.rankAt < 0.25 ? 1.12f : 1.0f;
        DrawHudModule(c, L.rank, alpha, pop, [&](const HudPen& p, ImVec2) {
            const float d = 68.0f, label = L.rank.always ? 0.0f : 18.0f, bw = 84.0f;
            const float labelW = L.rank.always ? 0.0f : HudPen::W(p.value, 12.0f, "NEW RANK");
            const float w = std::max(bw, labelW), cx = w * 0.5f;
            p.Slab(cx - bw * 0.5f, 0.0f, cx + bw * 0.5f, d - 8.0f, rc, 14.0f);
            if (L.rank.ring) {
                p.Fill(cx - bw * 0.5f, d - 4.0f, cx + bw * 0.5f, d - 1.0f, IM_COL32(255, 255, 255, 40));
                p.Fill(cx - bw * 0.5f, d - 4.0f, cx - bw * 0.5f + bw * std::clamp(share, 0.0f, 1.0f), d - 1.0f, rc);
            }
            const float lw = HudPen::W(p.display, 40.0f, letter);
            p.Text(p.display, 40.0f, cx - lw * 0.5f, 6.0f, kHudInk, letter, 1.0f, false);
            if (!L.rank.always) p.Text(p.value, 12.0f, cx - labelW * 0.5f, d + 3.0f, rc, "NEW RANK", 1.0f, false);
            return ImVec2(w, d + label);
        });
    }

    // ---- the style mode (rm/style.h, 2026-12-01): the stage's time left, the gauge's letter with its bar, its multiplier ----
    if (s.styleOn) {
        // Wesker's call (style_call.h, style_voice.h; the user, 2026-12-03): each change of the letter within a stage calls its
        // word, a newer call cutting the one playing; the slab unrolls the word as he says it (DrawStyleSlab).
        rmre5::stylevoice::EnsureLoaded(g->paths.modDir);
        const long long stageKey = (static_cast<long long>(g_panel.generation) << 40) ^ (static_cast<long long>(g_panel.arena) << 24) ^
                                   static_cast<long long>(g_panel.epoch);
        if (const int called = rmre5::stylecall::Step(g_styleCall, stageKey, std::clamp(s.styleLetter, 0, 4), now); called >= 0) {
            rmre5::stylevoice::Call(called);
        }
        const rmre5::stylecall::Reveal reveal =
            rmre5::stylecall::RevealAt(g_styleCall, rmre5::stylevoice::ClipFor(g_styleCall.calling), now);
        static constexpr const char* kLetter[5] = {"D", "C", "B", "A", "S"};
        const ImU32 kLetterColour[5] = {kHudDim, kHudGood, kHudGold, kHudAccent, kHudRed};
        const int letter = std::clamp(s.styleLetter, 0, 4);
        const ImU32 lc = kLetterColour[letter];
        const std::string left = Clock(s.styleLeft);
        char mult[16];
        std::snprintf(mult, sizeof(mult), "x%.1f", s.styleMult);
        const bool hurry = s.styleLeft <= 10.0;
        // A letter gained pops for a moment.
        static int shownLetter = -1;
        static double letterAt = -100.0;
        if (letter != shownLetter) {
            if (shownLetter >= 0 && letter > shownLetter) letterAt = now;
            shownLetter = letter;
        }
        const float pop = now - letterAt >= 0.0 && now - letterAt < 0.25 ? 1.1f : 1.0f;
        // The clock's changes (Bonus Time, missions done and missed; the user's pick "the clock flashes"): its seconds stamp
        // above it for two seconds, the clock gold (red for a loss) as they land.
        static int shownClock = -1;
        static double clockAt = -100.0;
        if (s.clockSerial != shownClock) {
            if (shownClock >= 0 && s.clockSerial > shownClock) clockAt = now;
            shownClock = s.clockSerial;
        }
        const double clockFor = now - clockAt;
        const bool stamping = clockFor >= 0.0 && clockFor < 2.0;
        DrawHudModule(c, L.style, 1.0f, pop, [&](const HudPen& p, ImVec2) {
            const hudlayout::Style& m = L.style;
            float x = 0.0f;
            const float h = 46.0f;
            if (m.clock) {
                const ImU32 tint = stamping && clockFor < 0.6 ? (s.clockChange < 0.0 ? kHudRed : kHudGold) : hurry ? kHudRed : kHudWhite;
                const float clockW = p.Text(p.display, 34.0f, x, 2.0f, tint, left.c_str());
                if (stamping) {
                    char stamp[24];
                    if (s.clockChange == 0.0) std::snprintf(stamp, sizeof(stamp), "MAX");
                    else std::snprintf(stamp, sizeof(stamp), "%+.0f S", s.clockChange);
                    const float rise = static_cast<float>(std::min(1.0, clockFor / 0.3)) * 6.0f;
                    p.Text(p.value, 16.0f, x + clockW * 0.5f - HudPen::W(p.value, 16.0f, stamp) * 0.5f, -14.0f - rise,
                           s.clockChange < 0.0 ? kHudRed : s.clockChange == 0.0 ? kHudDim : kHudGold, stamp);
                }
                x += clockW + 14.0f;
            }
            if (m.gauge) {
                const float slabX = x;
                x += 54.0f;
                const float bw = std::max(60.0f, m.width - x);
                p.Text(p.value, 14.0f, x, 4.0f, lc, "STYLE", 1.0f, false);
                if (m.mult) {
                    const float mw = HudPen::W(p.value, 16.0f, mult);
                    p.Text(p.value, 16.0f, x + bw - mw, 3.0f, kHudWhite, mult);
                }
                p.Fill(x, 27.0f, x + bw, 33.0f, IM_COL32(255, 255, 255, 36), 2.0f);
                p.Fill(x, 27.0f, x + bw * static_cast<float>(std::clamp(s.styleFill, 0.0, 1.0)), 33.0f, lc, 2.0f);
                x += bw;
                // The letter's slab last, over the label and the bar its word unrolls across.
                DrawStyleSlab(p, slabX, kLetter[letter][0], lc, reveal, g_styleCall.calling == letter);
            } else if (m.mult) {
                x += p.Text(p.value, 18.0f, x, 12.0f, lc, mult);
            }
            return x > 0.0f ? ImVec2(x, h) : ImVec2(0, 0);
        });
    }

    // ---- a style stage's missions (rm/missions.h; the user's look A, "make it take a bit less space"): the order card under the
    // clock: it slides in, its marks fill, its time runs down; done it flashes and shows its points, missed it says so; the streak
    // ("show it in the UI") as x1.25 and up. Split screen: each player's card, side by side. ----
    for (int seat = 0; seat < 2; ++seat) {
        hudlayout::Mission m = L.mission;
        if (s.split && !s.bonusCard) m.x += (seat == 0 ? -0.55f : 0.55f) * m.width;
        if (!s.styleOn && m.anchor == hudlayout::Anchor::TopCenter) m.y = UnderCounter(m.y);  // a Bonus Time card: under the counter
        // Online both screens show the same card, marked whose hourglass it was (the Hourglasses online workshop, "look" same).
        const char* bonus = !s.groupCardTitle.empty() ? s.groupCardTitle.c_str() : !s.online ? "BONUS TIME" : online_bonus::CardTitle(s.bonusOwner, s.bonusViewer);
        DrawMissionCard(c, m, s, seat, s.bonusCard ? bonus : s.split ? (seat == 0 ? "P1 ORDER" : "P2 ORDER") : "ORDER", now);
    }

    // ---- a "?" stop's contract (contract_card.h): what it asks and pays, for the whole arena ----
    DrawContractCard(c, L.contract, s, now);
    DrawBetCard(c, L.contract, s, now);  // the Quartermaster's Bet, in the same place (never with a contract)

    // ---- the run's curses (curse_card.h): in the contract card's place, under it when one shows there ----
    {
        hudlayout::Curse m = L.curse;
        const bool samePlace = m.anchor == L.contract.anchor && m.x == L.contract.x && m.y == L.contract.y;
        if (samePlace && L.contract.on && (s.contract || s.bet || s.ruleCards[0])) m.y += 56.0f * L.contract.scale * c.text + 8.0f;
        DrawCurseCard(c, m, s, now, s.owner, ascension);
    }

    // ---- Frailty: what the last shots cost, rising off the health ring (curse_toll.h). Split screen: beside each player's tag ----
    {
        const cursetoll::Pop& pop = g_curseTolls[static_cast<std::size_t>(std::clamp(s.owner, 0, 1))];
        if (const cursetoll::Pop::Look look = pop.At(now); look.alpha > 0.0f) {
            hudlayout::Toll m = g_ownRingAt ? hudlayout::BesideRing(L.toll, g_ownRingAt->x, g_ownRingAt->y) : L.toll;
            m.y += look.lift * m.scale;  // anchored to the bottom: up
            const std::string text = cursetoll::Text(pop.share);
            DrawHudModule(c, m, look.alpha, 1.0f, [&](const HudPen& p, ImVec2) {
                return ImVec2(p.Text(p.display, 24.0f, 0.0f, 0.0f, kHudBlood, text.c_str()), 28.0f);
            });
        }
    }
    // ---- G-Virus Surge: each of its heals rising off the health ring in green, in the cost's place (the Sherry surge rework,
    // 2026-12-27); a cost rising at the same moment keeps its place and the heal goes over it ----
    {
        const std::size_t seat = static_cast<std::size_t>(std::clamp(s.owner, 0, 1));
        const cursetoll::Pop& pop = g_surgeHeals[seat];
        if (const cursetoll::Pop::Look look = pop.At(now); look.alpha > 0.0f) {
            hudlayout::Toll m = g_ownRingAt ? hudlayout::BesideRing(L.toll, g_ownRingAt->x, g_ownRingAt->y) : L.toll;
            m.y += look.lift * m.scale;  // anchored to the bottom: up
            if (g_curseTolls[seat].At(now).alpha > 0.0f) m.y += 30.0f * m.scale;
            const std::string text = cursetoll::HealText(pop.share);
            DrawHudModule(c, m, look.alpha, 1.0f, [&](const HudPen& p, ImVec2) {
                return ImVec2(p.Text(p.display, 24.0f, 0.0f, 0.0f, kHudHeal, text.c_str()), 28.0f);
            });
        }
    }

    // ---- the boss bar: its health and phase, under the game's counter (online: a champion fight's, the host's reading) ----
    const rm::MapDef* arenaMap = s.online ? nullptr : CurrentMap();
    struct BossBar {
        float share = 0.0f;
        int phase = 1, phases = 1;
        std::string title;  // a champion boss's (the New Enemies workshop, pq-titles): its title, affixes, a pause
        std::array<float, 4> marks{-1.0f, -1.0f, -1.0f, -1.0f};  // where the bar stops until something is done (El Gigante's climbs)
        // A Nightmare's second boss (the Boss Alternative workshop: "a second boss gets its own health bar under the first with
        // its name").
        bool second = false;
        float secondShare = 0.0f;
        std::string secondName;
        std::array<float, 4> secondMarks{-1.0f, -1.0f, -1.0f, -1.0f};  // ... and where its bar stops (El Gigante's second)
    };
    std::optional<BossBar> bossBar;
    if (arenaMap && arenaMap->boss && g->boss.unit) {
        if (const auto hp = engine::ReadHp(g->boss.unit); hp && hp->max > 0) {
            const int phases = static_cast<int>(arenaMap->boss->phases.size()) + 1;
            bossBar = BossBar{static_cast<float>(std::clamp(static_cast<double>(hp->hp) / hp->max, 0.0, 1.0)),
                              std::min(phases, 1 + (g_bossDown.unit == g->boss.unit ? g_bossDown.index + (g_bossDown.down ? 0 : 1) : 0)), phases};
            if (bingounits::IsGiant(g->boss.unit)) bossBar->marks = bingounits::GiantMarks(g->boss.unit);
        }
    } else if (s.champion && s.champion->max > 0) {  // online the host's reading, offline a route champion's
        bossBar = BossBar{static_cast<float>(std::clamp(static_cast<double>(s.champion->hp) / s.champion->max, 0.0, 1.0)),
                          std::max(1, static_cast<int>(s.champion->phase)), std::max(1, static_cast<int>(s.champion->phases))};
        if (!s.online) {
            if (const auto view = g->run->ChampionBoss(); view && view->boss) {
                std::string title = Upper(Plain(view->title.empty() ? view->name : view->title));
                for (const std::string& a : view->affixes) title += std::string("   ") + AffixTitle(a);
                if (g->run->ChampionPaused(now)) title += "   INVULNERABLE";
                bossBar->title = std::move(title);
            }
        } else if ((s.champion->state & online_champion::kTitled) && s.champion->kind < g->content->economy().champions.classes.size()) {
            // Online (2026-12-21, the workshop's B): the host's champion boss as its heartbeat names it, on both PCs.
            const auto& cls = g->content->economy().champions.classes[s.champion->kind];
            std::string title = Upper(Plain(cls.title.empty() ? cls.name : cls.title));
            for (const std::string& a : online_champion::AffixNames(s.champion->affixes)) title += std::string("   ") + AffixTitle(a);
            if (s.champion->state & online_champion::kPaused) title += "   INVULNERABLE";
            bossBar->title = std::move(title);
        }
        // Project Bingo online (2026-12-25): El Gigante's bar stops at his climbs' marks on both PCs (his rules are the config's).
        if (s.online && OnlineGiantStanding()) bossBar->marks = OnlineGiantMarks();
    }
    // A Nightmare boss: its name and mutators over its bar, its second boss's bar under it; the second's alone once the boss
    // fell first. Online too (2026-12-23, NIGHTMARE online): the host's fight on both PCs (OnlineNightmareBars).
    {
        const NightmareBarsView nightmare = NightmareBars();
        if (!nightmare.title.empty()) {
            if (bossBar && nightmare.bossStanding) {
                bossBar->title = nightmare.title;
                bossBar->second = nightmare.second;
                bossBar->secondShare = nightmare.secondShare;
                bossBar->secondName = nightmare.secondName;
                bossBar->secondMarks = nightmare.secondMarks;
            } else if (nightmare.second) {
                bossBar = BossBar{nightmare.secondShare, 1, 1};
                bossBar->title = nightmare.secondName;
                bossBar->marks = nightmare.secondMarks;
            }
        }
    }
    if (bossBar) {
        {
            const int phases = bossBar->phases;
            const int litPips = L.boss.phases ? combathud::LitPhasePips(bossBar->phase, phases) : 0;
            const float share = bossBar->share;
            const std::string& title = bossBar->title;
            const std::array<float, 4>& marks = bossBar->marks;
            const bool marked = marks[0] > 0.0f;
            const bool second = bossBar->second;
            const float secondShare = bossBar->secondShare;
            const std::string& secondName = bossBar->secondName;
            const std::array<float, 4>& secondMarks = bossBar->secondMarks;
            DrawHudModule(c, L.boss, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
                const float w = L.boss.width;
                constexpr const char* kPhaseLabel = "PHASES LEFT";
                constexpr float kPipWidth = 10.0f, kPipStep = 15.0f;
                const float pipsW = litPips > 0 ? HudPen::W(p.value, 13.0f, kPhaseLabel) + 6.0f + kPipWidth +
                                                     static_cast<float>(phases - 1) * kPipStep : 0.0f;
                const float titleW = title.empty() ? 0.0f : HudPen::W(p.value, 13.0f, title.c_str());
                const float secondW = second ? HudPen::W(p.value, 12.0f, secondName.c_str()) : 0.0f;
                const float width = std::max({w, pipsW, titleW, secondW});
                const float bx = (width - w) * 0.5f;
                // Finished (the Refine the HUD workshop): a dark track, the red with a glow and a lit top.
                p.Fill(bx - 1.0f, -1.0f, bx + w + 1.0f, 5.0f, IM_COL32(0, 0, 0, 140), 2.5f);
                p.Fill(bx, 0.0f, bx + w, 4.0f, IM_COL32(255, 255, 255, 30), 2.0f);
                if (share > 0.0f) {
                    p.Fill(bx, -1.5f, bx + w * share, 5.5f, HudFade(kHudRed, 0.25f), 3.0f);
                    p.Fill(bx, 0.0f, bx + w * share, 4.0f, kHudRed, 2.0f);
                    p.Fill(bx, 0.0f, bx + w * share, 1.5f, IM_COL32(255, 190, 170, 110), 1.0f);
                }
                // His bar stops at a mark until he is climbed (the user's "marks on his bar only"): gold while it is ahead or
                // reached, gone once the bar is past it.
                for (const float mark : marks) {
                    if (mark <= 0.0f || share < mark - 0.01f) continue;
                    const float mx = bx + w * mark;
                    p.Fill(mx - 2.0f, 0.0f, mx + 2.0f, 11.0f, IM_COL32(16, 21, 18, 230));
                    p.Fill(mx - 1.0f, 0.0f, mx + 1.0f, 10.0f, kHudGold);
                }
                if (pipsW > 0.0f) {
                    float x = (width - pipsW) * 0.5f;
                    x += p.Text(p.value, 13.0f, x, 8.0f, kHudDim, kPhaseLabel) + 6.0f;
                    for (int i = 1; i <= phases; ++i) {
                        p.Slab(x, 11.5f, x + kPipWidth, 20.5f, i <= litPips ? kHudRed : IM_COL32(255, 255, 255, 51), 3.0f);
                        x += kPipStep;
                    }
                    if (p.list && p.alpha > 0.0f && mo.phasePips != litPips) {
                        mo.phasePips = litPips;
                        RM_LOGI("hud: boss phase %d of %d, red pips left %d", bossBar->phase, phases, litPips);
                    }
                }
                const float below = pipsW > 0.0f ? 24.0f : marked ? 11.0f : 4.0f;
                float bottom = below;
                if (!title.empty()) {
                    p.Text(p.value, 13.0f, (width - titleW) * 0.5f, below + 4.0f, kHudRed, title.c_str(), 1.0f, false);
                    bottom = below + 20.0f;
                }
                if (second) {
                    // The second boss: its name, then its own thinner bar.
                    p.Text(p.value, 12.0f, (width - secondW) * 0.5f, bottom + 4.0f, kHudDim, secondName.c_str(), 1.0f, false);
                    const float y = bottom + 20.0f;
                    p.Fill(bx - 1.0f, y - 1.0f, bx + w + 1.0f, y + 4.0f, IM_COL32(0, 0, 0, 140), 2.5f);
                    p.Fill(bx, y, bx + w, y + 3.0f, IM_COL32(255, 255, 255, 30), 2.0f);
                    if (secondShare > 0.0f) {
                        p.Fill(bx, y - 1.0f, bx + w * secondShare, y + 4.0f, HudFade(kHudRed, 0.25f), 3.0f);
                        p.Fill(bx, y, bx + w * secondShare, y + 3.0f, kHudRed, 2.0f);
                    }
                    bottom = y + 3.0f;
                    // Its marks as the first's (El Gigante's second: one at half).
                    for (const float mark : secondMarks) {
                        if (mark <= 0.0f || secondShare < mark - 0.01f) continue;
                        const float mx = bx + w * mark;
                        p.Fill(mx - 2.0f, y, mx + 2.0f, y + 9.0f, IM_COL32(16, 21, 18, 230));
                        p.Fill(mx - 1.0f, y, mx + 1.0f, y + 8.0f, kHudGold);
                        bottom = y + 9.0f;
                    }
                }
                return ImVec2(width, bottom);
            });
        }
    }

    // ---- the virus meter: stacks to its most, READY, then the form's seconds ----
    if (own.charm.charm) {
        const StackCounter& v = own.charm;
        const bool uro = v.transformed > 0.0, ready = !uro && v.ready;
        const ImU32 col = uro ? kHudRed : ready ? kHudGold : kHudWarn;
        const double duration = v.charm->transform.special.duration_seconds > 0 ? v.charm->transform.special.duration_seconds : 12.0;
        const float fill = uro ? static_cast<float>(std::clamp(v.transformed / duration, 0.0, 1.0))
                               : static_cast<float>(v.stacks) / static_cast<float>(std::max(1, v.most));
        const std::string label = uro ? "UROBOROS" : Upper(Plain(v.charm->name)).find("VIRUS") != std::string::npos ? "VIRUS" : Upper(Plain(v.charm->name));
        const std::string value = uro ? std::to_string(static_cast<int>(std::ceil(v.transformed))) + " s"
                                : ready ? std::string("READY") : std::to_string(v.stacks) + " / " + std::to_string(v.most);
        // Over the skill rings: up by their second row when three or four sit two by two (skill_keys.h).
        hudlayout::Virus virus = pickuphud::Above(L.virus, g_pickupSide, L.specials);
        virus.y += skillkeys::LiftOver(L.virus, L.virus.width * L.virus.scale * c.text, L.specials, g_specialsBlock);
        DrawHudModule(c, virus, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
            const float w = L.virus.width;
            p.Text(p.value, 14.0f, 0.0f, 0.0f, col, label.c_str());
            const float vw = HudPen::W(p.value, 14.0f, value.c_str());
            p.Text(p.value, 14.0f, w - vw, 0.0f, col, value.c_str());
            p.Fill(0.0f, 20.0f, w, 26.0f, IM_COL32(255, 255, 255, 31), 1.0f);
            p.Fill(0.0f, 20.0f, w * fill, 26.0f, col, 1.0f);
            if (L.virus.ticks && !uro && v.most > 1 && v.most <= 60) {
                for (int i = 1; i < v.most; ++i) {
                    const float tx = w * static_cast<float>(i) / static_cast<float>(v.most);
                    p.Fill(tx - 0.5f, 20.0f, tx + 0.5f, 26.0f, IM_COL32(16, 21, 18, 230));
                }
            }
            return ImVec2(w, 26.0f);
        });
    }

    // ---- messages: the run's latest notes ----
    {
        const auto toasts = g->toasts.Active();
        std::vector<std::string> shown;
        for (auto it = toasts.rbegin(); it != toasts.rend() && static_cast<int>(shown.size()) < L.messages.count; ++it) shown.push_back(it->text);
        std::reverse(shown.begin(), shown.end());  // newest last
        if (!shown.empty()) {
            const hudlayout::Anchor a = L.messages.anchor;
            const bool right = a == hudlayout::Anchor::TopRight || a == hudlayout::Anchor::BottomRight;
            const bool centre = a == hudlayout::Anchor::TopCenter || a == hudlayout::Anchor::BottomCenter;
            DrawHudModule(c, L.messages, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
                const float w = L.messages.width, fs = 14.0f;
                float y = 0.0f;
                for (const std::string& t : shown) {
                    const ImVec2 ts = p.value->CalcTextSizeA(fs, FLT_MAX, w - 20.0f, t.c_str());
                    const float bw = ts.x + 20.0f, bh = ts.y + 8.0f;
                    const float x = right ? w - bw : centre ? (w - bw) * 0.5f : 0.0f;
                    p.Slab(x, y, x + bw, y + bh, kHudSlab, 6.0f);
                    p.Slab(x, y, x + 6.0f, y + bh, kHudAccent, 3.0f);
                    if (p.list) {
                        p.list->AddText(p.value, p.S(fs), p.P(x + 12.0f, y + 4.0f), HudFade(kHudGold, p.alpha), t.c_str(), nullptr,
                                        p.S(w - 20.0f));
                    }
                    y += bh + 5.0f;
                }
                return ImVec2(w, y - 5.0f);
            });
        }
    }

    // ---- online: the partner's name as the Season Shop dresses it (flex-hud; a plain one is not shown) ----
    if (s.online && g_season.partner && !g_season.partner->Plain()) {
        static double nameReadAt = -10.0;
        static std::string partnerName;
        if (now - nameReadAt > 1.0) {
            nameReadAt = now;
            partnerName = online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER");
        }
        const namelook::Look& look = *g_season.partner;
        hudlayout::Partner plate = L.partner;  // over the partner's health (own_hud_draw.inc)
        const bool corner = plate.anchor == hudlayout::Anchor::BottomRight && g_ownHudTop[0] > 0.0f;
        if (corner) plate.y = std::max(plate.y, g_ownHudTop[0] + 6.0f);
        DrawHudModule(c, plate, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
            constexpr float kPx = 18.0f;
            const float titlePx = kPx * 0.62f;
            float w = 14.0f + kPx * 0.5f + HudPen::W(p.value, kPx, partnerName.c_str()) + kPx * 0.6f;
            if (!look.badge.empty()) w += kPx * 1.15f;
            if (!look.metal.empty()) w += kPx * 0.4f + HudPen::W(p.value, kPx * 0.62f, look.metalName.c_str()) + kPx;
            if (!look.title.empty()) w = std::max(w, 14.0f + kPx * 0.5f + HudPen::W(p.value, titlePx, look.title.c_str()) + kPx * 0.6f + kPx * 1.15f);
            const float h = look.title.empty() ? kPx + 10.0f : kPx * 1.62f + 12.0f;
            if (p.list) {
                namelook::DrawLine(p.list, p.value, p.P(0.0f, 0.0f), p.P(w, h), p.S(kPx), partnerName, look, HudFade(kHudWhite, p.alpha), now,
                                   true, p.alpha);
                if (corner && plate.on) g_ownHudTop[0] = std::max(g_ownHudTop[0], plate.y + h * p.scale);  // the weapon's card over it
            }
            return ImVec2(w, h);
        });
    }
}
