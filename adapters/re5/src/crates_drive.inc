// ---- The Credits crate in the SHOP (crate_menus.h; desk card shop, the user's answers on the Credits Shop and Crate workshop,
// 2026-12-27, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh) -------------------------------------------------------------
// The LOOKS tab (after VOICES): the crates (A opens one, X five, Y what's inside and the odds) and the stage clear poses (A buys,
// then wears); the WARDROBE's crate finishes (A wears, X twice scraps); the opening (ScreenId::CrateOpen: the style boxes'
// reel, a lane a crate); the lobby's wire of what this player wears from them. What is worn: crates_state.inc.

void OpenWardrobe(const std::string& tab, const std::string& open, const std::string& focus, bool fromShop);  // wardrobe_drive.inc

// A key of the crates' squares and rows.
bool IsCrateKey(const std::string& key) {
    return key.rfind(cratemenus::kCrateKey, 0) == 0 || key.rfind(cratemenus::kPoseKey, 0) == 0 || key.rfind(cratemenus::kDropKey, 0) == 0 ||
           key.rfind(cratemenus::kTauntSlotKey, 0) == 0 || key.rfind(cratemenus::kTauntKey, 0) == 0 || key == cratemenus::kClearKey;
}

// A finish on a gun as the menus show it (the gun's own picture, painted as the drop paints), once a key.
void AddCratePicture(std::map<std::string, gunlooks::FinishPicture>& out, const std::string& gunId, const std::string& finishId, int pattern,
                     int wear) {
    if (!g_crates.cat) return;
    const rm::crates::Gun* gun = g_crates.cat->FindGun(gunId);
    const rm::crates::Finish* f = g_crates.cat->FindFinish(finishId);
    if (gun == nullptr || f == nullptr) return;
    const std::string key = cratemenus::PictureKey(gun->id, f->id, pattern, wear);
    if (!g_crates.pictures.insert(key).second) return;
    out[key] = gunlooks::FinishPicture{gun->item, rm::crates::DropPaint(*f, pattern, wear)};
}

// configs\crates.json, after the season's catalogue (the crates' name looks join it, hidden: never on its shelf) and the
// profile: the menus' pictures of each finish on each gun (the reel's cards) and of each drop kept.
void LoadCrates(const Paths& paths) {
    std::string text;
    if (!ReadText(paths.configDir / L"crates.json", text)) {
        RM_LOGI("crates: no configs\\crates.json in this install; no crates");
        return;
    }
    std::string error;
    auto cat = rm::crates::LoadCatalogue(text, &error);
    if (!cat) {
        RM_LOGW("crates: configs\\crates.json does not read (%s); no crates this time", error.c_str());
        return;
    }
    // Local art only. A matching partner needs the print even when the developer shelf is hidden.
    for (auto& f : cat->finishes) {
        if (!f.paint.design || (f.review.empty() && !review::Released(*cat, f.id))) continue;
        for (int i = 0; i < (f.paint.Fixed() ? rm::crates::kWears : 1); ++i) {
            const auto stem = f.paint.Fixed() ? f.id + "-" + rm::crates::WearName(i) : f.id;
            unsigned width = 0, height = 0;
            rm::gunfinish::Bytes pixels;
            if (icons::DecodePng(paths.configDir / L"finishes" / (stem + ".png"), width, height, pixels))
                f.layers[static_cast<std::size_t>(i)] = rm::gunfinish::ReadInk(*f.paint.design, width, height, pixels);
            if (!f.layers[static_cast<std::size_t>(i)]) RM_LOGW("finish: missing or invalid artwork %s", stem.c_str());
        }
        if (!f.paint.Fixed()) f.layers.fill(f.layers.front());
    }
    g_crates.cat = std::move(cat);
    const rm::crates::Catalogue& c = *g_crates.cat;
    if (g_season.catalogue) rm::crates::AddTo(*g_season.catalogue, c);
    else RM_LOGI("crates: no season catalogue here: the crates' name looks don't show (their finishes and poses do)");
    std::map<std::string, gunlooks::FinishPicture> pictures;
    g_crates.samples.Load(c, g->settings.developerMode);
    for (const auto& [key, d] : g_crates.samples.choices) AddCratePicture(pictures, d.gun, d.finish, d.pattern, d.wear);
    for (const rm::crates::Crate& crate : c.crates) {
        for (const rm::crates::Entry& e : rm::crates::Contents(c, crate))
            if (!e.look) AddCratePicture(pictures, e.gun, e.finish, 0, 0);
    }
    const rm::CratesRecord& rec = g->run->profile().crates;
    for (const rm::CrateDrop& d : rec.drops) AddCratePicture(pictures, d.gun, d.finish, d.pattern, d.wear);
    gunlooks::AddFinishPictures(pictures);
    RM_LOGI("crates: %zu crate(s), %zu finish(es) on %zu gun(s), %zu name look(s), %zu pose(s); this profile: %lld opened, %zu finish(es) kept, "
            "%zu look(s), %zu pose(s) (%s worn), %d free crate(s)%s",
            c.crates.size(), c.finishes.size(), c.guns.size(), c.looks.size(), c.poses.size(), static_cast<long long>(rec.opened), rec.drops.size(),
            rec.looks.size(), rec.poses.size(), rec.pose.empty() ? "none" : rec.pose.c_str(), rec.free,
            CratesForShow() ? "; the unlocked package: crates open for show, every look and pose worn" : "");
}

// The LOOKS tab's squares.
std::vector<shopshelf::Good> CrateLooksGoods(const rm::RunController& run) {
    cratemenus::LooksInputs in;
    if (!g_crates.cat) return {};
    const rm::Profile& profile = run.profile();
    in.cat = &*g_crates.cat;
    in.credits = profile.credits.balance();
    in.free = profile.crates.free;
    in.now = SeasonNow();
    in.show = CratesForShow();
    in.poses = profile.crates.poses;
    in.looks = profile.crates.looks;
    in.pose = rm::crates::ClearPick(*g_crates.cat, profile, CratesEverything());
    in.fresh = g_shop.fresh;
    in.note = g_crates.note;
    in.noteKey = g_crates.noteKey;
    in.plain = Plain;
    return cratemenus::LooksGoods(in);
}

// The WARDROBE's TAUNTS (the Taunts workshop, 2026-12-29): the set, the stage clear's pick, the taunts owned.
std::vector<shopshelf::Good> CrateTauntGoods(const rm::RunController& run) {
    cratemenus::TauntInputs in;
    if (!g_crates.cat) return {};
    const rm::Profile& profile = run.profile();
    in.cat = &*g_crates.cat;
    in.set = rm::crates::WornTaunts(*g_crates.cat, profile, CratesEverything());
    in.clear = rm::crates::ClearPick(*g_crates.cat, profile, CratesEverything());
    in.picked = std::clamp(g_crates.tauntSlot, 0, rm::crates::kTauntSlots - 1);
    in.owned = profile.crates.poses;
    in.show = CratesEverything();
    in.fresh = g_season.wardrobeFresh;
    in.note = g_crates.note;
    in.noteKey = g_crates.noteKey;
    in.plain = Plain;
    return cratemenus::TauntGoods(in);
}

// The WARDROBE's STAGE CLEAR choices (its TAUNTS tab).
std::vector<shopshelf::Good> CrateClearGoods(const rm::RunController& run) {
    cratemenus::TauntInputs in;
    if (!g_crates.cat) return {};
    const rm::Profile& profile = run.profile();
    in.cat = &*g_crates.cat;
    in.clear = rm::crates::ClearPick(*g_crates.cat, profile, CratesEverything());
    in.owned = profile.crates.poses;
    in.show = CratesEverything();
    in.fresh = g_season.wardrobeFresh;
    in.note = g_crates.note;
    in.noteKey = g_crates.noteKey;
    in.plain = Plain;
    return cratemenus::ClearGoods(in);
}

// The WARDROBE's crate finishes (its GUNS, a slot a gun).
std::vector<shopshelf::Good> CrateDropGoods(const rm::RunController& run) {
    cratemenus::DropInputs in;
    if (!g_crates.cat) return {};
    in.cat = &*g_crates.cat;
    in.rec = &run.profile().crates;
    in.note = g_crates.note;
    in.noteKey = g_crates.noteKey;
    in.armed = Now() - g_crates.scrapArmedAt <= 5.0 ? g_crates.scrapArmed : 0;
    in.fresh = g_season.wardrobeFresh;
    in.plain = Plain;
    auto goods = cratemenus::DropGoods(in);
    g_crates.samples.Append(*g_crates.cat, goods);
    return goods;
}

// Opens `count` of the crate (a free crate first): what it drew on ScreenId::CrateOpen. False when it did not open (its note says
// why, on its square).
bool OpenCrateNow(rm::RunController& run, const std::string& crateId, int count) {
    if (!g_crates.cat) return false;
    const rm::crates::Crate* crate = g_crates.cat->FindCrate(crateId);
    if (crate == nullptr) return false;
    if (!review::Complete(*g_crates.cat, *crate)) {
        g_crates.noteKey = cratemenus::kCrateKey + crateId;
        g_crates.note = "MISSING FINISH ART. REPAIR THE INSTALL BEFORE OPENING.";
        RM_LOGW("crates: %s not opened, artwork missing", crateId.c_str());
        return false;
    }
    const std::string now = SeasonNow();
    const rm::CratesRecord& rec = run.profile().crates;
    const std::uint64_t seed = rm::Fnv1a64(now + "/" + std::to_string(GetTickCount64()) + "/" + std::to_string(rec.next_serial) + "/" +
                                           std::to_string(rec.opened) + "/" + crateId);
    const bool show = CratesForShow();
    const int freeBefore = rec.free;
    const auto opened = run.OpenCrate(*g_crates.cat, crateId, count, seed, now.substr(0, 10), now, show);
    g_crates.noteKey = cratemenus::kCrateKey + crateId;
    if (!opened.ok()) {
        const std::int64_t price = crate->price * std::max(0, count - std::min(freeBefore, count));
        g_crates.note = run.HasActiveRun()                             ? "CRATES OPEN BETWEEN RUNS."
                        : price > run.profile().credits.balance() ? "SHORT BY " + Upper(rm::CreditsText(price - run.profile().credits.balance())) + "."
                                                                    : "NOT OPENED: " + Upper(opened.status().message) + ".";
        RM_LOGI("crates: %s x%d not opened: %s", crateId.c_str(), count, opened.status().message.c_str());
        return false;
    }
    g_crates.note.clear();
    g_crates.openedCrate = crateId;
    g_crates.opened = *opened;
    g_crates.openedShow = show;
    g_crates.openedId = static_cast<std::uint32_t>(seed | 1u);
    std::map<std::string, gunlooks::FinishPicture> pictures;
    std::string got;
    for (const rm::crates::Draw& d : opened->draws) {
        if (!d.what.look) AddCratePicture(pictures, d.what.gun, d.what.finish, d.pattern, d.wear);
        got += (got.empty() ? "" : "; ") + std::string(rm::RarityName(d.what.rarity)) + " " +
               (d.what.look ? d.what.item : d.what.finish + " " + d.what.gun + " #" + std::to_string(d.pattern) + " " + rm::crates::WearName(d.wear));
    }
    if (!pictures.empty()) gunlooks::AddFinishPictures(pictures);
    RM_LOGI("crates: opened %d %s%s (%d free, %lld Credits): %s", count, crateId.c_str(), show ? " for show (the unlocked package: nothing kept)" : "",
            opened->free_used, static_cast<long long>(opened->spent), got.c_str());
    return true;
}

// The opening's rows: what it gave (WEARING once worn), OPEN ANOTHER, OPEN FIVE, BACK TO THE SHOP.
std::vector<nativemenu::Item> CrateOpenedItems(const rm::RunController& run) {
    if (!g_crates.cat) return {};
    const rm::crates::Crate* crate = g_crates.cat->FindCrate(g_crates.openedCrate);
    cratemenus::OpenedInputs in;
    in.cat = &*g_crates.cat;
    in.crate = crate;
    in.draws = g_crates.opened.draws;
    in.drops = g_crates.opened.drops;
    in.credits = run.profile().credits.balance();
    in.free = run.profile().crates.free;
    in.show = g_crates.openedShow;
    in.plain = Plain;
    std::vector<nativemenu::Item> items = cratemenus::OpenedItems(in);
    if (g_crates.openedShow) return items;
    const rm::season::Look looks = CrateLookWorn();
    for (nativemenu::Item& item : items) {
        if (item.key.rfind(cratemenus::kWonKey, 0) != 0) continue;
        const std::size_t k = static_cast<std::size_t>(std::atoi(item.key.c_str() + std::string(cratemenus::kWonKey).size()));
        if (k >= g_crates.opened.draws.size()) continue;
        const rm::crates::Draw& d = g_crates.opened.draws[k];
        if (d.what.taunt) continue;  // A opens it in the WARDROBE's TAUNTS (its help says so)
        bool worn = false;
        if (d.what.look) {
            const rm::crates::Look* look = g_crates.cat->FindLook(d.what.item);
            worn = look != nullptr && LookSlot(looks, look->item.kind) == d.what.item;
        } else if (k < g_crates.opened.drops.size() && g_crates.opened.drops[k] > 0) {
            const rm::CrateDrop* on = rm::crates::WornOn(run.profile(), d.what.gun);
            worn = on != nullptr && on->serial == g_crates.opened.drops[k];
        }
        if (worn) {
            item.detail = "WEARING";
            item.help += "\nWearing it: A takes it off.";
        } else {
            item.help += "\nA wears it now.";
        }
    }
    return items;
}

// ScreenId::CrateOpen: the reel over what it gave (the style boxes' panel).
void CrateOpenScreen(const rm::RunController& run, nativemenu::Screen& screen) {
    screen.panel = nativemenu::Panel::Reward;
    screen.money = run.profile().credits.balance();
    screen.credits = true;
    screen.chooseWord = "Select";
    const rm::crates::Crate* crate = g_crates.cat ? g_crates.cat->FindCrate(g_crates.openedCrate) : nullptr;
    if (crate == nullptr || g_crates.opened.draws.empty()) {
        screen.header = "CRATE";
        screen.empty_help = "Nothing opened. B: the SHOP.";
        return;
    }
    const std::size_t n = g_crates.opened.draws.size();
    screen.header = Upper(Plain(crate->name)) + (n > 1 ? "   " + std::to_string(n) + " OPENED" : std::string("   OPENED")) +
                    (g_crates.openedShow ? "   FOR SHOW" : "");
    screen.roulette = cratemenus::Wheel(*g_crates.cat, *crate, g_crates.opened.draws, g_crates.openedId, Plain);
    screen.items = CrateOpenedItems(run);
}

// A on the opening's rows.
nativemenu::Decision CrateOpenDecide(rm::RunController& run, int index) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    const std::vector<nativemenu::Item> items = CrateOpenedItems(run);
    if (index < 0 || index >= static_cast<int>(items.size()) || !g_crates.cat) return d;
    const nativemenu::Item& item = items[static_cast<std::size_t>(index)];
    const std::string& key = item.key;
    if (key == cratemenus::kBackKey) {
        d.outcome = Outcome::Back;
        return d;
    }
    if (key == cratemenus::kAgainKey || key == cratemenus::kFiveKey) {
        if (item.locked || !OpenCrateNow(run, g_crates.openedCrate, key == cratemenus::kFiveKey ? 5 : 1)) {
            d.outcome = Outcome::Denied;
            return d;
        }
        d.outcome = Outcome::Refresh;
        d.focus = key;
        return d;
    }
    if (key.rfind(cratemenus::kWonKey, 0) != 0 || g_crates.openedShow) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const std::size_t k = static_cast<std::size_t>(std::atoi(key.c_str() + std::string(cratemenus::kWonKey).size()));
    if (k >= g_crates.opened.draws.size()) return d;
    const rm::crates::Draw& draw = g_crates.opened.draws[k];
    d.focus = key;
    // A taunt it gave: the WARDROBE's TAUNTS on it (the Wardrobe out of the shop workshop, w-shop: "A on a row of what it gave
    // wears it"; it is in the set's first empty slot already), B back here.
    if (draw.what.taunt) {
        int slot = 0;
        const rm::crates::TauntSet set = rm::crates::WornTaunts(*g_crates.cat, run.profile(), CratesEverything());
        for (int i = 0; i < rm::crates::kTauntSlots; ++i)
            if (set[static_cast<std::size_t>(i)] == draw.what.item) slot = i;
        OpenWardrobe(wardrobe::kTaunts, wardrobe::kTauntSlot + std::to_string(slot), cratemenus::kTauntKey + draw.what.item, true);
        d.outcome = Outcome::Push;
        d.next = nativemenu::ScreenId::Wardrobe;
        return d;
    }
    if (draw.what.look) {
        const auto slot = run.WearCrateLook(*g_crates.cat, draw.what.item, CratesEverything());
        if (!slot) {
            d.outcome = Outcome::Denied;
            return d;
        }
        if (LookSlot(CrateLookWorn(), *slot) == draw.what.item) run.ClearAchievementLook(*slot);
        AchievementLooksChanged();
        RM_LOGI("crates: %s worn from the opening", draw.what.item.c_str());
    } else {
        const std::int64_t serial = k < g_crates.opened.drops.size() ? g_crates.opened.drops[k] : 0;
        if (serial <= 0) {
            d.outcome = Outcome::Denied;
            return d;
        }
        const auto worn = run.WearCrateDrop(*g_crates.cat, serial);
        if (!worn.ok()) {
            d.outcome = Outcome::Denied;
            return d;
        }
        RM_LOGI("crates: drop %lld (%s on the %s) %s from the opening", static_cast<long long>(serial), draw.what.finish.c_str(), draw.what.gun.c_str(),
                *worn ? "worn" : "taken off");
    }
    d.outcome = Outcome::Refresh;
    return d;
}

// A on the LOOKS tab's crates and poses and the WARDROBE's crate finishes.
nativemenu::Decision CrateShopDecide(rm::RunController& run, const std::string& key) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    d.focus = key;
    if (!g_crates.cat) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const rm::crates::Catalogue& cat = *g_crates.cat;
    const auto say = [&](std::string note) {
        g_crates.note = std::move(note);
        g_crates.noteKey = key;
        d.outcome = Outcome::Refresh;
    };
    if (key.rfind(cratemenus::kCrateKey, 0) == 0) {
        if (!OpenCrateNow(run, key.substr(std::string(cratemenus::kCrateKey).size()), 1)) {
            d.outcome = Outcome::Refresh;  // its note says why
            return d;
        }
        d.outcome = Outcome::Push;
        d.next = nativemenu::ScreenId::CrateOpen;
        return d;
    }
    // The WARDROBE's TAUNTS: A on a slot picks it; on a taunt puts it there; on the stage clear's changes it.
    if (key.rfind(cratemenus::kTauntSlotKey, 0) == 0) {
        g_crates.tauntSlot = std::clamp(std::atoi(key.c_str() + std::string(cratemenus::kTauntSlotKey).size()), 0, rm::crates::kTauntSlots - 1);
        say("PICKED: A ON ONE OF YOUR TAUNTS PUTS IT HERE.");
        return d;
    }
    if (key.rfind(cratemenus::kTauntKey, 0) == 0) {
        const std::string id = key.substr(std::string(cratemenus::kTauntKey).size());
        const int slot = std::clamp(g_crates.tauntSlot, 0, rm::crates::kTauntSlots - 1);
        const rm::Status st = run.SetTauntSlot(cat, slot, id, CratesEverything());
        Report(st, ("menu taunt " + id).c_str());
        if (!st.ok()) {
            say("NOT SET: " + Upper(st.message) + ".");
            return d;
        }
        RM_LOGI("taunts: %s in the set's %s", id.c_str(), rm::crates::SlotName(slot));
        say(std::string("IN YOUR SET'S ") + rm::crates::SlotName(slot) + ".");
        g_crates.noteKey = cratemenus::kTauntSlotKey + std::to_string(slot);
        d.focus = key;
        return d;
    }
    if (key == cratemenus::kClearKey) {
        // Your own, RANDOM FROM MY SET, then each taunt owned, round again.
        std::vector<std::string> order = {"", rm::crates::kRandomPose};
        for (const rm::crates::Pose& p : cat.poses) {
            if (rm::crates::TauntOwned(cat, run.profile(), p.id, CratesEverything())) order.push_back(p.id);
        }
        const std::string now = rm::crates::ClearPick(cat, run.profile(), CratesEverything());
        auto it = std::find(order.begin(), order.end(), now);
        const std::string next = it == order.end() || std::next(it) == order.end() ? order.front() : *std::next(it);
        const rm::Status st = run.SetClearPose(cat, next, CratesEverything());
        Report(st, "menu clear pose");
        if (!st.ok()) {
            say("NOT CHANGED: " + Upper(st.message) + ".");
            return d;
        }
        RM_LOGI("taunts: the stage clear plays %s", next.empty() ? "the character's own taunt" : next.c_str());
        say("AT THE STAGE CLEAR: " + cratemenus::TauntLabel(cat, next.empty() ? std::string(rm::crates::kOwnTaunt) : next, Plain) + ".");
        return d;
    }
    if (key.rfind(cratemenus::kPoseKey, 0) == 0) {
        const std::string id = key.substr(std::string(cratemenus::kPoseKey).size());
        const rm::crates::Pose* pose = cat.FindPose(id);
        if (pose == nullptr) {
            d.outcome = Outcome::Denied;
            return d;
        }
        const bool owned = run.profile().crates.poses.count(id) > 0 || CratesForShow();
        if (!owned) {
            if (run.profile().credits.balance() < pose->price) {
                d.outcome = Outcome::Denied;
                return d;
            }
            const auto bought = run.BuyPose(cat, id);
            Report(bought.ok() ? rm::Status::Success() : bought.status(), ("menu pose " + id).c_str());
            if (!bought.ok()) {
                say(run.HasActiveRun() ? "POSES ARE BOUGHT BETWEEN RUNS." : "NOT BOUGHT: " + Upper(bought.status().message) + ".");
                return d;
            }
            if (ShopGoal() == key) SetShopGoal(std::string());
            int slot = -1;
            for (int i = 0; i < rm::crates::kTauntSlots; ++i)
                if (run.profile().crates.taunts[static_cast<std::size_t>(i)] == id) slot = i;
            RM_LOGI("crates: taunt %s bought for %lld Credits%s%s", id.c_str(), static_cast<long long>(pose->price), slot >= 0 ? ", in the set's " : " (the set is full)",
                    slot >= 0 ? rm::crates::SlotName(slot) : "");
            say(slot >= 0 ? std::string("YOURS, IN YOUR SET'S ") + rm::crates::SlotName(slot) + "." : std::string("YOURS: YOUR SET IS FULL. A AGAIN: THE WARDROBE'S TAUNTS."));
            return d;
        }
        say("YOURS: THE WARDROBE'S TAUNTS PUT IT IN YOUR SET.");
        return d;
    }
    if (const auto it = g_crates.samples.choices.find(key); it != g_crates.samples.choices.end()) {
        const auto& sample = it->second;
        g_crates.samples.Toggle(sample);
        RM_LOGI("finish review: %s %s #%d %s %s", sample.gun.c_str(), sample.finish.c_str(), sample.pattern,
                rm::crates::WearName(sample.wear), g_crates.samples.on.count(sample.gun) ? "on" : "off");
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (!key.starts_with(cratemenus::kDropKey)) {
        d.outcome = Outcome::Denied;
        return d;
    }
    // A crate finish: worn on its gun (over the season's finish on it), or taken off.
    const std::int64_t serial = std::atoll(key.c_str() + std::string(cratemenus::kDropKey).size());
    const rm::CrateDrop* selected = rm::crates::FindDrop(run.profile(), serial);
    if (selected && g_crates.samples.on.count(selected->gun) && rm::crates::WornOn(run.profile(), selected->gun) == selected) {
        g_crates.samples.on.erase(selected->gun);
        d.outcome = Outcome::Refresh;
        return d;
    }
    const auto worn = run.WearCrateDrop(cat, serial);
    if (!worn.ok()) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const rm::CrateDrop* drop = rm::crates::FindDrop(run.profile(), serial);
    if (drop) g_crates.samples.on.erase(drop->gun);
    RM_LOGI("crates: drop %lld (%s) %s", static_cast<long long>(serial), drop != nullptr ? rm::crates::DropName(cat, *drop).c_str() : "?",
            *worn ? "worn" : "taken off");
    say(*worn ? "WEARING IT: IN YOUR RUNS FROM THE NEXT ARENA." : "TAKEN OFF.");
    return d;
}

// X on a crate (five at once) and on a crate finish (twice within five seconds: scrapped for a quarter of its crate's price).
nativemenu::Decision CrateShopPress(rm::RunController& run, const std::string& key) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    d.focus = key;
    if (!g_crates.cat) {
        d.outcome = Outcome::Denied;
        return d;
    }
    if (key.rfind(cratemenus::kCrateKey, 0) == 0) {
        if (!OpenCrateNow(run, key.substr(std::string(cratemenus::kCrateKey).size()), 5)) {
            d.outcome = Outcome::Refresh;
            return d;
        }
        d.outcome = Outcome::Push;
        d.next = nativemenu::ScreenId::CrateOpen;
        return d;
    }
    // X on a slot of the set: emptied.
    if (key.rfind(cratemenus::kTauntSlotKey, 0) == 0) {
        const int slot = std::clamp(std::atoi(key.c_str() + std::string(cratemenus::kTauntSlotKey).size()), 0, rm::crates::kTauntSlots - 1);
        if (run.ClearTauntSlot(slot)) RM_LOGI("taunts: the set's %s emptied", rm::crates::SlotName(slot));
        g_crates.note = std::string("YOUR SET'S ") + rm::crates::SlotName(slot) + " IS EMPTY.";
        g_crates.noteKey = key;
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (key.rfind(cratemenus::kDropKey, 0) != 0) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const std::int64_t serial = std::atoll(key.c_str() + std::string(cratemenus::kDropKey).size());
    const rm::CrateDrop* drop = rm::crates::FindDrop(run.profile(), serial);
    if (drop == nullptr) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const double now = Now();
    g_crates.noteKey = key;
    d.outcome = Outcome::Refresh;
    if (g_crates.scrapArmed != serial || now - g_crates.scrapArmedAt > 5.0) {
        g_crates.scrapArmed = serial;
        g_crates.scrapArmedAt = now;
        g_crates.note = "X AGAIN TO SCRAP IT FOR " + Upper(rm::CreditsText(rm::crates::ScrapValue(*g_crates.cat, *drop))) + ".";
        return d;
    }
    g_crates.scrapArmed = 0;
    const std::string name = rm::crates::DropName(*g_crates.cat, *drop);
    const auto got = run.ScrapCrateDrop(*g_crates.cat, serial);
    if (!got.ok()) {
        g_crates.note = run.HasActiveRun() ? "SCRAPPED BETWEEN RUNS ONLY." : "NOT SCRAPPED: " + Upper(got.status().message) + ".";
        return d;
    }
    RM_LOGI("crates: drop %lld (%s) scrapped for %lld Credits", static_cast<long long>(serial), name.c_str(), static_cast<long long>(*got));
    g_crates.note.clear();
    d.focus.clear();  // its square is gone: the cursor stays where it was
    return d;
}

// The taunts worn here and by the online partner: both sets and both stage clear poses (their lists' archives built and loaded
// with the stage). A RANDOM FROM MY SET clear draws from the set, which is loaded already.
std::vector<std::string> CratePosesWorn() {
    std::vector<std::string> out;
    const auto add = [&](const std::string& id) {
        if (!id.empty() && id != rm::crates::kOwnTaunt && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    for (const bool partner : {false, true}) {
        const rm::crates::Worn w = CrateWorn(partner);
        add(w.pose);
        for (const std::string& t : w.taunts) add(t);
    }
    return out;
}

// Each tick: what this player wears from the crates goes in the lobby (RogueMercenariesCrate), the partner's read once a change.
void DriveCrates() {
    if (!g_crates.cat) return;
    online_sessions::SetLocalCrate(rm::crates::WornWire(CrateWorn(false)));
    const std::string theirs = online_sessions::PartnerCrate();
    if (theirs == g_crates.partnerWire) return;
    g_crates.partnerWire = theirs;
    rm::crates::Worn worn;
    if (theirs.empty() || !rm::crates::ParseWornWire(theirs, &worn)) {
        if (!g_crates.partner.drops.empty() || !g_crates.partner.pose.empty() || rm::crates::TauntsIn(g_crates.partner.taunts) > 0)
            RM_LOGI("crates: the partner wears nothing from the crates now%s", theirs.empty() ? "" : " (a wire this version does not read)");
        g_crates.partner = {};
        return;
    }
    g_crates.partner = rm::crates::Known(*g_crates.cat, worn);
    std::string list;
    for (const rm::crates::Worn::Drop& drop : g_crates.partner.drops)
        list += (list.empty() ? "" : ", ") + drop.finish + " " + drop.gun + " #" + std::to_string(drop.pattern) + " " + rm::crates::WearName(drop.wear);
    const rm::crates::TauntSet& t = g_crates.partner.taunts;
    RM_LOGI("crates: the partner wears %zu crate finish(es)%s%s; pose %s; taunts %s / %s / %s / %s (painted and played here from this PC's own files)",
            g_crates.partner.drops.size(), list.empty() ? "" : ": ", list.c_str(), g_crates.partner.pose.empty() ? "their own taunt" : g_crates.partner.pose.c_str(),
            t[0].empty() ? "-" : t[0].c_str(), t[1].empty() ? "-" : t[1].c_str(), t[2].empty() ? "-" : t[2].c_str(), t[3].empty() ? "-" : t[3].c_str());
}

// A pose of the catalogue (UpdateModRedirects).
const rm::crates::Pose* CratePoseOf(const std::string& id) { return g_crates.cat ? g_crates.cat->FindPose(id) : nullptr; }
