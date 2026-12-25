// The announcer's words (voice_out.h; the Merchant and announcer workshop, 2026-12-20, Q8 "The words stamp in, like
// Style's letters"): ARENA 5, 25 COMBO, WARNING, ARENA CLEAR, RATED S+, RUN COMPLETE, RUN OVER land on a slab at the top
// centre as the voice starts (from 1.45 times their size, white turning to ink, the slab shaking), hold to the line's end
// and a moment more, then fade. Under the mission card (80) and the achievement card, over the boss bar (196). Included by
// mod.cpp after hud_modules.inc (HudCanvasNow, HudPen).

void DrawAnnouncerStamp() {
    const voiceout::Stamp st = voiceout::StampNow();
    if (!st.active || st.words.empty()) return;
    if (mapeditor::Open()) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    HudPen p;
    p.list = ImGui::GetForegroundDrawList();
    p.base = c.base;
    p.ox = c.ox;
    p.oy = c.oy;
    p.scale = 1.0f;
    p.body = c.body;
    p.value = c.value;
    p.display = c.display;
    if (p.display == nullptr) return;  // the fonts not loaded yet
    const stylecall::Reveal& r = st.reveal;
    p.alpha = r.fold > 0.0f ? std::max(0.0f, 1.0f - std::min(1.0f, r.fold)) : 1.0f;
    const bool alarm = st.words == "RUN OVER" || st.words == "WARNING";
    const bool rated = st.words.rfind("RATED", 0) == 0;
    const ImU32 slab = alarm ? kHudRed : rated ? kHudGold : kHudAccent;
    constexpr float kSize = 40.0f, kTop = 128.0f, kHeight = 50.0f, kSlant = 10.0f;
    const float wordW = HudPen::W(p.display, kSize, st.words.c_str());
    const float w = wordW + 44.0f;
    const float x = 640.0f - w * 0.5f + r.shakeX, y = kTop + r.shakeY;
    // A dark edge under the slab, then the slab, then the word landing on it, scaled about its middle and kept inside.
    p.FlatSlab(x - 3.0f, y - 3.0f, x + w + 3.0f, y + kHeight + 3.0f, kHudInk, kSlant);
    p.Slab(x, y, x + w, y + kHeight, slab, kSlant);
    const float scale = stylecall::StampScale(r.land);
    const float tx = x + 22.0f + wordW * 0.5f * (1.0f - scale), ty = y + 3.0f + 20.0f * (1.0f - scale);
    if (p.list) p.list->PushClipRect(p.P(x, y), p.P(x + w, y + kHeight), true);
    p.Text(p.display, kSize * scale, tx, ty, MixHudColour(IM_COL32(255, 255, 255, 255), kHudInk, r.land), st.words.c_str(), 1.0f, false);
    if (p.list) p.list->PopClipRect();
}
