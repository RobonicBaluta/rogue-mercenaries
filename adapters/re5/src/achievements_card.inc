// The achievement card (achievements_drive.inc keeps the cards and their turns): a small card at the top centre for 4 s,
// mid-fight too (the user's pick "a small card at the top for 4 s, clear of the HUD"). Its place: above the HUD's mission
// card (80) and the boss bar (196); a style run's gauge sits at the top centre (24), so there it goes under the mission card.
// Included by mod.cpp after hud_modules.inc (HudCanvasNow, HudPen).

void DrawAchievementCard(double now) {
    if (!g || !g->run) return;
    AchievementCard card;
    double age = 0.0;
    if (!CurrentAchievementCard(card, now, age)) return;
    if (overlay::IsFocused() || mapeditor::Open()) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    HudPen p;
    p.list = c.list;
    p.base = c.base;
    p.ox = c.ox;
    p.oy = c.oy;
    p.scale = c.text;
    p.body = c.body;
    p.value = c.value;
    p.display = c.display;
    // In (0.25 s, dropping a little) and out (the last 0.4 s).
    const float in = static_cast<float>(std::clamp(age / 0.25, 0.0, 1.0));
    const float out = static_cast<float>(std::clamp((kAchievementCardSeconds - age) / 0.4, 0.0, 1.0));
    p.alpha = std::min(in, out);

    using rm::achievements::Metal;
    const rm::achievements::Catalogue* cat = g->run->AchievementCatalogue();
    const rm::achievements::Def* def = cat != nullptr && card.welcome < 0 && card.more == 0 ? cat->Find(card.earned.id) : nullptr;
    const Metal metal = card.welcome >= 0 || card.more > 0 ? Metal::Gold : card.earned.metal;
    const std::uint32_t face = rm::achievements::MetalColour(metal), light = rm::achievements::MetalLight(metal);
    const ImU32 metalCol = IM_COL32((face >> 16) & 255, (face >> 8) & 255, face & 255, 255);
    const ImU32 lightCol = IM_COL32((light >> 16) & 255, (light >> 8) & 255, light & 255, 255);

    std::string kicker, name, right1, right2;
    std::string icon = "trophy";
    if (card.welcome >= 0) {
        kicker = "ACHIEVEMENTS";
        name = card.welcome > 0 ? std::to_string(card.welcome) + " EARNED BY YOUR RUNS SO FAR" : "EARN THEM FROM YOUR NEXT RUN";
        right1 = "ROGUE MENU";
    } else if (card.more > 0) {
        kicker = "ACHIEVEMENTS";
        name = "+" + std::to_string(card.more) + " MORE EARNED";
        right1 = "ROGUE MENU";
    } else {
        kicker = "ACHIEVEMENT  " + std::string(rm::achievements::MetalLabel(metal));
        name = card.earned.name;
        if (def != nullptr) {
            icon = def->icon;
            if (def->repeats && card.times > 1) kicker += "  " + std::to_string(card.times) + " TIMES";
        }
        right1 = "+" + std::to_string(cat != nullptr ? cat->PointsOf(metal) : 0) + " POINTS";
        if (card.earned.credits > 0) right2 = "+" + rm::season::Amount(card.earned.credits) + " CREDITS";
    }
    for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    // What it gave (qp-toast): "NEW TITLE: GHOST  IN YOUR WARDROBE" (a card can't take a button mid-fight: the WARDROBE wears it).
    std::string gave;
    if (!card.looks.empty()) {
        gave = card.looks.front();
        if (card.looks.size() > 1) gave += "  +" + std::to_string(card.looks.size() - 1) + " MORE";
        gave += "  IN YOUR WARDROBE";
    }

    constexpr float kName = 20.0f, kSmall = 12.0f, kIcon = 40.0f, kSlant = 12.0f;
    const float kH = gave.empty() ? 58.0f : 74.0f;
    const float nameW = std::max(HudPen::W(p.value, kName, name.c_str()), gave.empty() ? 0.0f : HudPen::W(p.value, kSmall, gave.c_str()));
    const float kickW = HudPen::W(p.value, kSmall, kicker.c_str());
    const float r1W = HudPen::W(p.value, kSmall, right1.c_str()), r2W = right2.empty() ? 0.0f : HudPen::W(p.value, kSmall, right2.c_str());
    const float rightW = std::max(r1W, r2W);
    const float w = std::max(330.0f, kSlant + 16.0f + kIcon + 14.0f + std::max(nameW, kickW) + 22.0f + rightW + 18.0f + kSlant);
    const bool styleRun = g->run->StyleRun();
    p.x0 = (1280.0f - w * p.scale) * 0.5f;
    p.y0 = (styleRun ? 136.0f : 22.0f) - (1.0f - in) * 10.0f;

    p.Slab(0.0f, 0.0f, w, kH, kHudSlab, kSlant);
    p.Slab(0.0f, 0.0f, kSlant + 8.0f, kH, metalCol, kSlant);  // the metal's band
    p.Fill(kSlant, 0.0f, w, 2.0f, lightCol);
    // The icon in its metal, on a disc of the metal's dark.
    const float ix = kSlant + 16.0f, iy = (kH - kIcon) * 0.5f;
    if (p.list) {
        const ImVec2 centre = p.P(ix + kIcon * 0.5f, iy + kIcon * 0.5f);
        p.list->AddCircleFilled(centre, p.S(kIcon * 0.56f), HudFade(IM_COL32(18, 11, 6, 235), p.alpha));
        p.list->AddCircle(centre, p.S(kIcon * 0.56f), HudFade(metalCol, p.alpha), 0, std::max(1.0f, p.S(2.0f)));
        if (const auto tex = icons::Texture(overlay::FrameDevice(), icon)) {
            const float in8 = kIcon * 0.16f;
            p.list->AddImage(static_cast<ImTextureID>(tex), p.P(ix + in8, iy + in8), p.P(ix + kIcon - in8, iy + kIcon - in8), ImVec2(0, 0),
                             ImVec2(1, 1), HudFade(lightCol, p.alpha));
        }
    }
    const float tx = ix + kIcon + 14.0f;
    p.Text(p.value, kSmall, tx, 9.0f, lightCol, kicker.c_str());
    p.Text(p.value, kName, tx, 25.0f, kHudWhite, name.c_str());
    if (!gave.empty()) p.Text(p.value, kSmall, tx, 51.0f, kHudGold, gave.c_str());
    const float rx = w - kSlant - 14.0f;
    p.Text(p.value, kSmall, rx - r1W, right2.empty() ? 23.0f : 14.0f, kHudGold, right1.c_str());
    if (!right2.empty()) p.Text(p.value, kSmall, rx - r2W, 32.0f, kHudGood, right2.c_str());
}
