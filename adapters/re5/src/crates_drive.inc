// ---- The Credits crate in the SHOP (crate_menus.h; desk card shop, the user's answers on the Credits Shop and Crate workshop,
// 2026-12-27, https://claude.ai/artifact/EhZnJ218uo6oJDpfo2M9Dh) -------------------------------------------------------------
// The LOOKS tab (after VOICES): the crates (A opens one, X five, Y what's inside and the odds) and the stage clear poses (A buys,
// then wears); the WARDROBE's crate finishes (A wears, X twice scraps); the opening (ScreenId::CrateOpen: the style boxes'
// reel, a lane a crate); the lobby's wire of what this player wears from them. What is worn: crates_state.inc.

// A key of the crates' squares and rows.
bool IsCrateKey(const std::string& key) {
    return key.rfind(cratemenus::kCrateKey, 0) == 0 || key.rfind(cratemenus::kPoseKey, 0) == 0 || key.rfind(cratemenus::kDropKey, 0) == 0;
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
    g_crates.cat = std::move(cat);
    const rm::crates::Catalogue& c = *g_crates.cat;
    if (g_season.catalogue) rm::crates::AddTo(*g_season.catalogue, c);
    else RM_LOGI("crates: no season catalogue here: the crates' name looks don't show (their finishes and poses do)");
    std::map<std::string, gunlooks::FinishPicture> pictures;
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
    in.pose = rm::crates::PoseWorn(*g_crates.cat, profile, CratesEverything());
    in.fresh = g_shop.fresh;
    in.note = g_crates.note;
    in.noteKey = g_crates.noteKey;
    in.plain = Plain;
    return cratemenus::LooksGoods(in);
}

// The WARDROBE's crate finishes (its FINISHES filter, a band a gun).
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
    return cratemenus::DropGoods(in);
}

// Opens `count` of the crate (a free crate first): what it drew on ScreenId::CrateOpen. False when it did not open (its note says
// why, on its square).
bool OpenCrateNow(rm::RunController& run, const std::string& crateId, int count) {
    if (!g_crates.cat) return false;
    const rm::crates::Crate* crate = g_crates.cat->FindCrate(crateId);
    if (crate == nullptr) return false;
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
            RM_LOGI("crates: pose %s bought for %lld Credits, worn", id.c_str(), static_cast<long long>(pose->price));
            say("YOURS, WORN: YOU PLAY IT AS EACH ARENA ENDS.");
            return d;
        }
        const auto worn = run.WearPose(cat, id, CratesEverything());
        if (!worn.ok()) {
            d.outcome = Outcome::Denied;
            return d;
        }
        RM_LOGI("crates: pose %s %s", id.c_str(), *worn ? "worn" : "taken off (the character's own taunt)");
        say(*worn ? "WEARING IT: YOU PLAY IT AS EACH ARENA ENDS." : "TAKEN OFF: YOUR CHARACTER'S OWN TAUNT.");
        return d;
    }
    // A crate finish: worn on its gun (over the season's finish on it), or taken off.
    const std::int64_t serial = std::atoll(key.c_str() + std::string(cratemenus::kDropKey).size());
    const auto worn = run.WearCrateDrop(cat, serial);
    if (!worn.ok()) {
        d.outcome = Outcome::Denied;
        return d;
    }
    const rm::CrateDrop* drop = rm::crates::FindDrop(run.profile(), serial);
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

// The stage clear poses worn here and by the online partner (their lists' archives built and loaded with the stage).
std::vector<std::string> CratePosesWorn() {
    std::vector<std::string> out;
    for (const bool partner : {false, true}) {
        const std::string pose = CrateWorn(partner).pose;
        if (!pose.empty() && std::find(out.begin(), out.end(), pose) == out.end()) out.push_back(pose);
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
        if (!g_crates.partner.drops.empty() || !g_crates.partner.pose.empty())
            RM_LOGI("crates: the partner wears nothing from the crates now%s", theirs.empty() ? "" : " (a wire this version does not read)");
        g_crates.partner = {};
        return;
    }
    g_crates.partner = rm::crates::Known(*g_crates.cat, worn);
    std::string list;
    for (const rm::crates::Worn::Drop& drop : g_crates.partner.drops)
        list += (list.empty() ? "" : ", ") + drop.finish + " " + drop.gun + " #" + std::to_string(drop.pattern) + " " + rm::crates::WearName(drop.wear);
    RM_LOGI("crates: the partner wears %zu crate finish(es)%s%s; pose %s (painted and played here from this PC's own files)",
            g_crates.partner.drops.size(), list.empty() ? "" : ": ", list.c_str(), g_crates.partner.pose.empty() ? "their own taunt" : g_crates.partner.pose.c_str());
}

// A pose of the catalogue (UpdateModRedirects).
const rm::crates::Pose* CratePoseOf(const std::string& id) { return g_crates.cat ? g_crates.cat->FindPose(id) : nullptr; }
