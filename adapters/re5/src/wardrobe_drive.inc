// ---- The WARDROBE, out of the SHOP (wardrobe_menus.h; desk card wardrobe-out-of-the-shop, the user's answers on the Wardrobe out
// of the shop workshop, 2026-12-29, https://claude.ai/artifact/GojpLsbhDCd3V9Biji8Ybx) ------------------------------------------
// Its own main menu row under PERKS (w-where "perks"), a locker in five tabs (w-layout "locker"; w-what "heard": the Merchant, the
// announcer and the albums on too; q-outfits "do": three saved outfits), the cursor's look tried on the lobby card, the partner's
// HUD and a leaderboard row (w-preview "three"), the worn one first then the newest (w-order "newest"), NEW until the cursor rests
// on it (q-new). The SHOP only sells now (w-shop "jump"): A on what it owns opens it here, and B goes back to it. Wearing goes
// through the season's, the achievements' and the crates' own wears (season_drive.inc, crates_drive.inc), as the SHOP's WARDROBE
// tab did; online nothing on the wire changes (the partner sees what is worn as before).

struct WardrobeVisit {
    std::string tab = wardrobe::kNameCard;  // the tab shown (the WARDROBE opens on the last one)
    std::string open;                       // the slot open ("" the tab's first)
    std::string focus;                      // the key the cursor opens on ("" the open slot)
    bool fromShop = false;                  // opened on one of the SHOP's squares: B from a look goes back to it
    std::string note, noteKey;              // the last press's outcome, on its square or slot (voices, music, outfits)
    wardrobe::Outfits outfits{};
    bool outfitsLoaded = false;
    int saveArmed = -1;                     // the saved outfit whose save was pressed once: again within five seconds saves over it
    double saveArmedAt = 0.0;
    std::vector<std::string> had;           // the looks' keys in the order they were first had (<data>\wardrobe_had.txt)
    bool hadLoaded = false;
    std::vector<std::string> shown;         // the screen's keys as last built
};
WardrobeVisit g_wardrobe;

// Opens the WARDROBE on `tab` and `open` ("" the last tab and slot), the cursor on `focus` (a look's key; "" the open slot).
void OpenWardrobe(const std::string& tab, const std::string& open, const std::string& focus, bool fromShop) {
    if (!tab.empty()) {
        g_wardrobe.tab = tab;
        g_wardrobe.open = open;
    }
    g_wardrobe.focus = focus;
    g_wardrobe.fromShop = fromShop;
    g_wardrobe.note.clear();
    g_wardrobe.noteKey.clear();
    g_wardrobe.saveArmed = -1;
    g_wardrobeOverShop = fromShop;
    RM_LOGI("wardrobe: opened on %s%s%s%s", g_wardrobe.tab.c_str(), g_wardrobe.open.empty() ? "" : (", " + g_wardrobe.open).c_str(),
            focus.empty() ? "" : (", " + focus).c_str(), fromShop ? " from the SHOP" : "");
}

// What a look's NEW is kept by (rm::CratesRecord::unseen, the achievements' looks seen): a look's id, a crate finish's "d<serial>",
// a taunt's id; "" none.
std::string WardrobeSeenId(const std::string& key) {
    if (key.rfind(seasonmenus::kWearKey, 0) == 0) return key.substr(std::string(seasonmenus::kWearKey).size());
    if (key.rfind(cratemenus::kDropKey, 0) == 0) return rm::crates::DropKey(std::atoll(key.c_str() + std::string(cratemenus::kDropKey).size()));
    if (key.rfind(cratemenus::kTauntKey, 0) == 0) return key.substr(std::string(cratemenus::kTauntKey).size());
    if (key.rfind(cratemenus::kClearPickKey, 0) == 0) return key.substr(std::string(cratemenus::kClearPickKey).size());
    return {};
}

// The looks had and not looked at yet (q-new: NEW stays until the cursor has rested on it).
std::set<std::string> WardrobeUnseen(const rm::RunController& run) {
    std::set<std::string> out(run.profile().crates.unseen.begin(), run.profile().crates.unseen.end());
    if (run.AchievementCatalogue() != nullptr) {
        std::vector<std::string> server;
        if (g_season.state && g_season.state->in_season)
            for (const rm::season::Owned& o : g_season.state->owned) server.push_back(o.item);
        for (const std::string& id : rm::looks::Unseen(*run.AchievementCatalogue(), run.profile(), server)) out.insert(id);
    }
    return out;
}

// The cursor rested on a look (or A chose it): its NEW goes, kept. False when it had none.
bool MarkWardrobeSeen(rm::RunController& run, const std::string& key) {
    const std::string id = WardrobeSeenId(key);
    if (id.empty() || g_season.wardrobeFresh.count(id) == 0) return false;
    if (run.profile().crates.unseen.count(id) > 0) run.MarkCratesSeen({id});
    else run.MarkLooksSeen({id});
    g_season.wardrobeFresh.erase(id);
    RM_LOGI("wardrobe: %s seen", id.c_str());
    return true;
}

// Each look's place in the order they were first had (1 the oldest), the new ones added (and kept) now. The first time (no file
// yet) the crates' finishes come in their serials' order.
std::map<std::string, std::int64_t> WardrobeOrder(std::vector<std::string> keys) {
    const std::filesystem::path file = ShopFile(L"wardrobe_had.txt");
    if (!g_wardrobe.hadLoaded) {
        g_wardrobe.hadLoaded = true;
        bool found = false;
        g_wardrobe.had = ReadShopLines(file, &found);
        if (!found) {
            const auto serial = [](const std::string& k) {
                return k.rfind(cratemenus::kDropKey, 0) == 0 ? std::atoll(k.c_str() + std::string(cratemenus::kDropKey).size()) : 0LL;
            };
            std::stable_sort(keys.begin(), keys.end(), [&](const std::string& a, const std::string& b) { return serial(a) < serial(b); });
        }
    }
    if (wardrobe::AddHad(g_wardrobe.had, keys)) WriteSeasonLines(file, g_wardrobe.had);
    return wardrobe::OrderOf(g_wardrobe.had);
}

wardrobe::Outfits& WardrobeOutfits() {
    if (!g_wardrobe.outfitsLoaded) {
        g_wardrobe.outfitsLoaded = true;
        std::string text;
        if (ReadText(ShopFile(L"wardrobe_outfits.json"), text)) g_wardrobe.outfits = wardrobe::ParseOutfits(text);
    }
    return g_wardrobe.outfits;
}

void SaveWardrobeOutfits() {
    const std::filesystem::path file = ShopFile(L"wardrobe_outfits.json");
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << wardrobe::OutfitsJson(g_wardrobe.outfits);
    if (!out) RM_LOGW("wardrobe: could not save %s", rm::PathText(file).c_str());
}

rm::season::Look OutfitLook(const wardrobe::Outfit& o) {
    rm::season::Look look;
    look.plate = o.plate;
    look.title = o.title;
    look.badge = o.badge;
    look.colour = o.colour;
    return look;
}

// A gun's name by the game's item (the season's guns, then the crates').
std::string WardrobeGunName(std::uint32_t item) {
    if (g_season.catalogue)
        for (const rm::season::GunDef& gun : g_season.catalogue->guns)
            if (gun.item == item) return namelook::Caps(Plain(gun.name));
    if (g_crates.cat)
        for (const rm::crates::Gun& gun : g_crates.cat->guns)
            if (gun.item == item) return namelook::Caps(Plain(gun.name));
    return "GUN";
}

// A look's name by its id ("" none), for an outfit's pieces.
std::string WardrobeLookName(const std::string& id) {
    if (id.empty() || !g_season.catalogue) return {};
    const rm::season::Item* it = g_season.catalogue->Find(id);
    if (it == nullptr) return namelook::Caps(id);
    return namelook::Caps(Plain(it->kind == rm::season::Kind::Title ? it->text : it->name));
}

// The WARDROBE as it stands: the locker's inputs and result, the season's rows (their try-on looks), the look each look tries on.
struct WardrobeNow {
    wardrobe::Inputs in;
    wardrobe::Result r;
    seasonmenus::ShopParts season;
    std::vector<rm::season::Look> looks;  // by Inputs::looks: the name card it shows (Plain: none)
};

WardrobeNow WardrobeShelfNow(rm::RunController& run) {
    using rm::season::Kind;
    WardrobeNow now;
    wardrobe::Inputs& in = now.in;
    const rm::Profile& profile = run.profile();
    g_season.wardrobeFresh = WardrobeUnseen(run);  // the season's, the crates' and the taunts' NEW read it
    SeasonResolveShown();
    const rm::season::Look shown = g_season.shownLook;
    in.tabs = {wardrobe::kNameCard, wardrobe::kGuns, wardrobe::kTaunts, wardrobe::kHeard, wardrobe::kOutfits};
    const auto noteFor = [&](const std::string& key) {
        return g_wardrobe.noteKey == key && !g_wardrobe.note.empty() ? g_wardrobe.note + "\n" : std::string();
    };
    const auto add = [&](const std::string& slot, shopshelf::Good good, const rm::season::Look& look = {}) {
        wardrobe::Look l;
        l.slot = slot;
        l.good = std::move(good);
        in.looks.push_back(std::move(l));
        now.looks.push_back(look);
        return in.looks.size() - 1;
    };
    const rm::season::Catalogue* cat = g_season.catalogue ? &*g_season.catalogue : nullptr;

    // NAME CARD: four slots, what is shown in each (the season's, an achievement's or a crate's).
    if (cat != nullptr) {
        struct CardSlot {
            const char* id;
            const char* kind;
            Kind k;
            const char* icon;
            const char* words;
        };
        static const CardSlot kCard[] = {
            {wardrobe::kBackground, "BACKGROUND", Kind::Plate, "badge", "background"},
            {wardrobe::kTitle, "TITLE", Kind::Title, "medal", "title"},
            {wardrobe::kIcon, "ICON", Kind::Badge, "badge", "icon"},
            {wardrobe::kColour, "NAME COLOUR", Kind::Colour, "flash", "name's colour"},
        };
        for (const CardSlot& c : kCard) {
            const std::string worn = LookSlot(shown, c.k);
            const rm::season::Item* it = worn.empty() ? nullptr : cat->Find(worn);
            wardrobe::Slot s;
            s.id = c.id;
            s.tab = wardrobe::kNameCard;
            s.kind = c.kind;
            s.name = it != nullptr ? namelook::Caps(Plain(c.k == Kind::Title ? it->text : it->name)) : std::string("NONE");
            s.empty = it == nullptr;
            s.icon = it != nullptr ? seasonmenus::ItemIcon(*it) : std::string(c.icon);
            if (c.k == Kind::Plate && it != nullptr && !it->picture.empty()) s.banner = it->picture;
            if (c.k == Kind::Colour && it != nullptr) s.swatch = it->color;
            s.help = std::string("Your ") + c.words + ": " + (it != nullptr ? s.name : std::string("none")) +
                     ".\nThe same for every character, where others see you: the lobby,\nBrowse Hosts, your partner's HUD, the run's end and the boards.\nA: the ones you have, beside it.";
            in.slots.push_back(std::move(s));
        }
        // The season's WARDROBE rows (season_drive.inc): what the wallet owns, the achievements' and the crates' name looks, the gun
        // finishes; each in its slot.
        now.season = SeasonShopParts();
        const seasonmenus::ShopParts& parts = now.season;
        for (std::size_t i = 0; i < parts.items.size(); ++i) {
            const nativemenu::Item& row = parts.items[i];
            if (row.category != seasonmenus::kWardrobeTab || row.key == "wear/none") continue;
            const std::string kind = i < parts.kinds.size() ? parts.kinds[i] : std::string();
            const bool finish = kind == "FINISHES";
            const std::string slot = kind == "BACKGROUNDS" ? std::string(wardrobe::kBackground)
                                     : kind == "TITLES"    ? std::string(wardrobe::kTitle)
                                     : kind == "ICONS"     ? std::string(wardrobe::kIcon)
                                     : kind == "COLOURS"   ? std::string(wardrobe::kColour)
                                     : finish && row.gameItem != 0 ? wardrobe::kGunSlot + std::to_string(row.gameItem)
                                                                   : std::string();
            if (slot.empty()) continue;
            const bool none = row.key == seasonmenus::kNoBannerKey;
            shopshelf::Good good;
            good.item = row;
            good.item.locked = none;
            good.owned = !none;
            good.counted = !none;
            good.equipped = row.detail == "WEARING";
            good.fresh = row.badge == "NEW";
            good.source = static_cast<int>(i);
            nativemenu::ShopShelf::Square& sq = good.square;
            const std::string word = i < parts.lines.size() ? parts.lines[i] : std::string();
            sq.line = finish ? (row.detail == "DEV" ? std::string("DEV") : std::string("SEASON FINISH")) : !word.empty() ? word : ShopSeasonLine(kind);
            sq.rarity = i < parts.rarity.size() ? parts.rarity[i] : 0u;
            sq.dim = none;
            // A season finish on a gun with a crate finish on it: covered (A puts it on again, the crate's comes off).
            if (finish && good.equipped && CrateDropOnGun(row.gameItem)) {
                good.equipped = false;
                good.item.detail = "COVERED";
                good.item.help += "\nA crate finish is on this gun now: A puts this one on again.";
                sq.chip = "COVERED";
            }
            if (row.detail == "DEV" && sq.chip.empty() && !good.equipped) sq.chip = "DEV";
            sq.action = none ? std::string() : good.equipped ? std::string("Take off") : std::string("Wear");
            const std::size_t at = add(slot, std::move(good), i < parts.looks.size() ? parts.looks[i] : rm::season::Look{});
            in.looks[at].last = none;
        }
    }
    // GUNS: the crates' finishes join the season's, one list a gun; a slot each gun that has one.
    for (shopshelf::Good& good : CrateDropGoods(run)) {
        if (good.item.gameItem == 0) continue;
        const std::string slot = wardrobe::kGunSlot + std::to_string(good.item.gameItem);
        add(slot, std::move(good));
    }
    {
        std::vector<std::uint32_t> guns;
        const auto addGun = [&](std::uint32_t item) {
            if (item != 0 && std::find(guns.begin(), guns.end(), item) == guns.end()) guns.push_back(item);
        };
        if (cat != nullptr)
            for (const rm::season::GunDef& gun : cat->guns) addGun(gun.item);
        if (g_crates.cat)
            for (const rm::crates::Gun& gun : g_crates.cat->guns) addGun(gun.item);
        for (const std::uint32_t item : guns) {
            const std::string id = wardrobe::kGunSlot + std::to_string(item);
            std::string worn;
            bool any = false;
            for (const wardrobe::Look& l : in.looks) {
                if (l.slot != id) continue;
                any = true;
                if (l.good.equipped) worn = l.good.item.label;
            }
            if (!any) continue;
            wardrobe::Slot s;
            s.id = id;
            s.tab = wardrobe::kGuns;
            s.kind = WardrobeGunName(item);
            s.name = worn.empty() ? std::string("OWN LOOK") : worn;
            s.empty = worn.empty();
            s.icon = "handgun";
            s.help = "Your " + s.kind + "'s finish: " + (worn.empty() ? std::string("its own look") : worn) +
                     ".\nIn your runs from the next arena; your online partner sees it too.\nA: its finishes, beside it (one worn a gun).";
            in.slots.push_back(std::move(s));
        }
    }

    // TAUNTS: the set's four slots and the stage clear's pick; the taunts owned beside the open one (the Taunts workshop's set).
    if (g_crates.cat) {
        const int openTaunt = wardrobe::NumberAfter(g_wardrobe.open, wardrobe::kTauntSlot);
        if (openTaunt >= 0) g_crates.tauntSlot = std::clamp(openTaunt, 0, rm::crates::kTauntSlots - 1);
        else if (g_wardrobe.tab == wardrobe::kTaunts && g_wardrobe.open.empty()) g_crates.tauntSlot = 0;
        const int picked = std::clamp(g_crates.tauntSlot, 0, rm::crates::kTauntSlots - 1);
        const rm::crates::TauntSet set = rm::crates::WornTaunts(*g_crates.cat, profile, CratesEverything());
        const auto crateNote = [&](const std::string& key) { return g_crates.noteKey == key && !g_crates.note.empty() ? g_crates.note + "\n" : std::string(); };
        std::optional<wardrobe::Slot> clear;
        std::vector<std::string> wheel;
        for (shopshelf::Good& good : CrateTauntGoods(run)) {
            const std::string key = good.item.key;
            if (key.rfind(cratemenus::kTauntSlotKey, 0) == 0) {
                if (wheel.empty()) wheel = good.square.wheel;  // the set as the fight's wheel, drawn beside each taunt
                const int n = std::clamp(std::atoi(key.c_str() + std::string(cratemenus::kTauntSlotKey).size()), 0, rm::crates::kTauntSlots - 1);
                const std::string& id = set[static_cast<std::size_t>(n)];
                wardrobe::Slot s;
                s.id = wardrobe::kTauntSlot + std::to_string(n);
                s.tab = wardrobe::kTaunts;
                s.list = "taunts";
                s.kind = std::string(rm::crates::SlotName(n)) + (n == rm::crates::TapSlot(set) ? "  (TAP)" : "");
                s.name = good.item.label;
                s.icon = good.item.icon;
                s.empty = id.empty();
                s.x = id.empty() ? std::string() : std::string("Empty");
                s.help = crateNote(key) + "Your set's " + rm::crates::SlotName(n) + ": " + (id.empty() ? std::string("empty") : good.item.label) +
                         ".\nA: your taunts, beside it; A on one puts it here." + (id.empty() ? std::string() : "\nX empties it.") +
                         "\nIn a fight: tap the taunt (L3 + R3, or the taunt key) for the top one;\nhold it for the wheel, and the D-pad (or 1 to 4) picks.";
                in.slots.push_back(std::move(s));
            } else if (key == cratemenus::kClearKey) {
                wardrobe::Slot s;
                s.id = wardrobe::kClearSlot;
                s.tab = wardrobe::kTaunts;
                s.kind = "STAGE CLEAR";
                s.counts = false;  // its choices are the taunts' again
                s.name = good.item.label;
                s.icon = good.item.icon;
                s.help = "What you play as each arena ends: " + good.item.label + ".\nA: the choices, beside it.";
                clear = std::move(s);
            } else if (key.rfind(cratemenus::kTauntKey, 0) == 0) {
                const std::string id = key.substr(std::string(cratemenus::kTauntKey).size());
                good.counted = true;  // the slots' "UP · 5", the tab's count, NEW and the newest first count them
                good.equipped = set[static_cast<std::size_t>(picked)] == id;  // worn first: the one in the open slot
                if (good.equipped) good.square.action.clear();
                good.square.wheel = wheel;
                good.square.wheelLit = picked;
                add("taunts", std::move(good));
            }
        }
        if (clear) in.slots.push_back(std::move(*clear));
        for (shopshelf::Good& good : CrateClearGoods(run)) add(wardrobe::kClearSlot, std::move(good));
    }

    // VOICES & MUSIC (w-what "heard"): the Merchant and the announcer in use, the albums on.
    {
        const voiceout::Setup using_ = VoiceSetup();
        const rm::StringSet ownedVoices = OwnedVoices();
        for (const bool merchant : {true, false}) {
            const std::string slot = merchant ? wardrobe::kMerchant : wardrobe::kAnnouncer;
            std::string inUse;
            bool any = false;
            for (const rm::voices::Pack& p : voiceout::Packs().packs) {
                if ((p.kind == rm::voices::Kind::Merchant) != merchant || !rm::voices::Owns(p, ownedVoices, g->settings.everythingUnlocked)) continue;
                any = true;
                const bool on = p.id == (merchant ? using_.merchant : using_.announcer);
                shopshelf::Good v;
                v.item.key = "voice/" + p.id;
                v.item.label = Upper(Plain(p.name));
                v.item.icon = merchant ? "person" : "radio";
                v.item.color = metamenus::HexColour(p.color);
                v.owned = true;
                v.equipped = on;
                if (on) inUse = v.item.label;
                v.square.line = merchant ? "THE MERCHANT" : "THE ANNOUNCER";
                v.square.who = Plain(p.who);
                v.square.chip = on ? "IN USE" : "";
                v.square.action = on ? std::string() : std::string("Use");
                v.square.y = "Hear it";
                const int volume = merchant ? g->settings.voiceMerchantVolume : g->settings.voiceAnnouncerVolume;
                v.item.help = noteFor(v.item.key) + Plain(p.who) +
                              (on ? (merchant ? "\nIn use: the Merchant you hear." : "\nIn use: the announcer you hear.") : std::string("\nA puts it in use.")) +
                              (volume <= 0 ? (merchant ? "\nMERCHANT VOICE is OFF in MOD SETTINGS." : "\nANNOUNCER is OFF in MOD SETTINGS.") : "") + "\nY: hear it.";
                add(slot, std::move(v));
            }
            if (!any) continue;
            wardrobe::Slot s;
            s.id = slot;
            s.tab = wardrobe::kHeard;
            s.kind = merchant ? "MERCHANT" : "ANNOUNCER";
            s.name = inUse.empty() ? std::string("NONE") : inUse;
            s.empty = inUse.empty();
            s.icon = merchant ? "person" : "radio";
            s.help = std::string(merchant ? "The Merchant you hear in the run's SHOP: " : "The announcer who calls your arenas: ") + s.name +
                     ".\nA: the ones you have, beside it. The SHOP's VOICES sells more.";
            in.slots.push_back(std::move(s));
        }
        const rm::StringSet ownedAlbums = OwnedAlbums();
        const rm::music::Selection playing = PlayingSelection(ownedAlbums);
        std::vector<std::string> on;
        std::string onIcon;
        bool any = false;
        for (const rm::music::Album& a : g->albums.albums) {
            if (ownedAlbums.count(a.id) == 0) continue;
            any = true;
            const bool isOn = std::find(playing.begin(), playing.end(), a.id) != playing.end();
            shopshelf::Good m;
            m.item.key = "album/" + a.id;
            m.item.label = Upper(Plain(a.title));
            m.item.icon = metamenus::AlbumIcon(a);
            m.item.color = metamenus::HexColour(a.color);
            m.owned = true;
            m.equipped = isOn;
            if (isOn) {
                on.push_back(m.item.label);
                if (onIcon.empty()) onIcon = m.item.icon;
            }
            m.square.line = Upper(Plural(static_cast<std::int64_t>(a.tracks.size()), "song"));
            m.square.who = a.composer.empty() ? std::string("An album") : "An album by " + Plain(a.composer);
            m.square.chip = isOn ? "ON" : "";
            m.square.action = isOn ? (playing.size() > 1 ? std::string("Switch off") : std::string()) : std::string("Switch on");
            m.item.help = noteFor(m.item.key) + m.square.who + ": " + Plural(static_cast<std::int64_t>(a.tracks.size()), "song") + "." +
                          (isOn ? (playing.size() > 1 ? "\nOn: it plays in your runs and the menus. A switches it off."
                                                      : "\nOn, the only music on: switch another on first.")
                                : std::string("\nA switches it on: it plays in the arenas, the boss fights and the menus.")) +
                          "\nThe View button's MUSIC switches them too.";
            add(wardrobe::kMusicSlot, std::move(m));
        }
        if (any) {
            wardrobe::Slot s;
            s.id = wardrobe::kMusicSlot;
            s.tab = wardrobe::kHeard;
            s.kind = "MUSIC";
            s.name = on.empty() ? std::string("THE GAME'S OWN") : on.front() + (on.size() > 1 ? " +" + std::to_string(on.size() - 1) : std::string());
            s.icon = onIcon.empty() ? std::string("star") : onIcon;
            s.help = "The albums that play in the arenas, the boss fights and the menus:\n" + std::to_string(on.size()) + " on.\nA: the ones you have, beside it; A on one switches it.";
            in.slots.push_back(std::move(s));
        }
    }

    // OUTFITS (q-outfits "do"): three whole looks, PUT IT ON and SAVE WHAT I WEAR beside the open one, and what it holds.
    {
        const wardrobe::Outfits& outfits = WardrobeOutfits();
        for (int n = 0; n < wardrobe::kOutfitCount; ++n) {
            const wardrobe::Outfit& o = outfits[static_cast<std::size_t>(n)];
            const std::string slot = wardrobe::kOutfitSlot + std::to_string(n);
            const std::string words = "OUTFIT " + std::to_string(n + 1);
            wardrobe::Slot s;
            s.id = slot;
            s.tab = wardrobe::kOutfits;
            s.kind = words;
            s.counts = false;
            s.name = !o.saved ? std::string("EMPTY") : !o.name.empty() ? o.name : std::string("SAVED");
            s.empty = !o.saved;
            s.icon = "person";
            s.x = o.saved ? std::string("Save over it") : std::string("Save here");
            s.help = noteFor(wardrobe::SlotKey(slot)) +
                     (o.saved ? words + ": your name card, gun finishes, taunt set and stage clear, as you saved them.\nA: put it on, or save what you wear over it."
                              : words + " is empty.\nX (or A, then SAVE WHAT I WEAR) keeps what you wear now in it:\nyour name card, gun finishes, taunt set and stage clear.");
            in.slots.push_back(std::move(s));
            const rm::season::Look look = OutfitLook(o);
            const auto action = [&](const std::string& key, const std::string& label, const std::string& line, const std::string& a, const std::string& help,
                                    const rm::season::Look& tryOn) {
                shopshelf::Good good;
                good.item.key = key;
                good.item.label = label;
                good.item.icon = "person";
                good.item.help = noteFor(key) + help;
                good.owned = true;
                good.counted = false;
                good.square.line = line;
                good.square.action = a;
                in.looks[add(slot, std::move(good), tryOn)].pinned = true;
            };
            if (o.saved)
                action(wardrobe::kPutOnKey + std::to_string(n), "PUT IT ON", words, "Put on",
                       "Puts on everything in " + words + " at once: the name card,\nthe gun finishes, the taunt set and the stage clear.", look);
            const bool armed = g_wardrobe.saveArmed == n && Now() - g_wardrobe.saveArmedAt <= 5.0;
            action(wardrobe::kSaveKey + std::to_string(n), o.saved ? "SAVE OVER IT" : "SAVE WHAT I WEAR", words, armed ? "Save: sure?" : "Save",
                   o.saved ? "Keeps what you wear now in " + words + ", in place of what it has.\nPress twice." : "Keeps what you wear now in " + words + ".",
                   shown);
            if (!o.saved) continue;
            // What it holds, one square each (A does nothing).
            int piece = 0;
            const auto pieceOf = [&](const std::string& label, const std::string& line, const std::string& icon) {
                shopshelf::Good good;
                good.item.key = wardrobe::kPieceKey + std::to_string(n) + "/" + std::to_string(piece);
                good.item.label = label;
                good.item.icon = icon;
                good.item.help = line + " in " + words + ": " + label + ".";
                good.owned = true;
                good.counted = false;
                good.square.line = line;
                if (piece == 0) good.square.section = "IN IT";
                ++piece;
                add(slot, std::move(good), look);
            };
            for (const auto& [id, line, icon] : {std::tuple<std::string, const char*, const char*>{o.plate, "BACKGROUND", "badge"},
                                                 {o.title, "TITLE", "medal"},
                                                 {o.badge, "ICON", "badge"},
                                                 {o.colour, "NAME COLOUR", "flash"}}) {
                if (!id.empty()) pieceOf(WardrobeLookName(id), line, icon);
            }
            for (const std::string& f : o.finishes) {
                if (cat == nullptr) break;
                const rm::season::Item* it = cat->Find(f);
                if (it == nullptr) continue;
                const rm::season::GunDef* gun = cat->FindGun(it->gun);
                pieceOf(namelook::Caps(Plain(it->name)), gun != nullptr ? namelook::Caps(Plain(gun->name)) : std::string("GUN FINISH"), "handgun");
            }
            for (const std::int64_t serial : o.drops) {
                if (!g_crates.cat) break;
                const rm::CrateDrop* d = rm::crates::FindDrop(profile, serial);
                if (d == nullptr) continue;  // scrapped since
                const rm::crates::Gun* gun = g_crates.cat->FindGun(d->gun);
                pieceOf(rm::crates::DropName(*g_crates.cat, *d), gun != nullptr ? namelook::Caps(Plain(gun->name)) : std::string("GUN FINISH"), "handgun");
            }
            if (g_crates.cat) {
                std::string taunts;
                for (int t = 0; t < rm::crates::kTauntSlots; ++t)
                    if (!o.taunts[static_cast<std::size_t>(t)].empty()) taunts += (taunts.empty() ? "" : ", ") + cratemenus::TauntLabel(*g_crates.cat, o.taunts[static_cast<std::size_t>(t)], Plain);
                pieceOf(taunts.empty() ? std::string("NO TAUNTS") : taunts, "TAUNT SET", "person");
                pieceOf(cratemenus::TauntLabel(*g_crates.cat, o.clear.empty() ? std::string(rm::crates::kOwnTaunt) : o.clear, Plain), "STAGE CLEAR", "person");
            }
        }
    }

    // The order they were had in, the tab and the slot.
    std::vector<std::string> keys;
    for (const wardrobe::Look& l : in.looks)
        if (l.good.counted) keys.push_back(l.good.item.key);
    const std::map<std::string, std::int64_t> order = WardrobeOrder(std::move(keys));
    for (wardrobe::Look& l : in.looks) {
        if (const auto it = order.find(l.good.item.key); it != order.end()) l.order = it->second;
    }
    in.tab = g_wardrobe.tab;
    in.open = g_wardrobe.open;
    in.empty = "Nothing for this slot yet: the SHOP, the crates and your achievements fill it.";
    now.r = wardrobe::Build(in);
    g_wardrobe.tab = now.r.tab;
    g_wardrobe.open = now.r.open;
    return now;
}

// The item at `index` of the WARDROBE as last built, in `now` (the same key); -1 when it is gone.
int WardrobeIndexNow(const WardrobeNow& now, int index) {
    if (index < 0) return -1;
    if (static_cast<std::size_t>(index) >= g_wardrobe.shown.size()) return index < static_cast<int>(now.r.items.size()) ? index : -1;
    const std::string& key = g_wardrobe.shown[static_cast<std::size_t>(index)];
    for (std::size_t i = 0; i < now.r.items.size(); ++i)
        if (now.r.items[i].key == key) return static_cast<int>(i);
    return -1;
}

// The try-on's looks by item: a slot's the card as worn now (NAME CARD and OUTFITS), a look's the card it makes.
std::shared_ptr<const nativemenu::SeasonShop> WardrobeSeasonCard(const WardrobeNow& now) {
    if (!g_season.catalogue) return nullptr;
    auto card = std::make_shared<nativemenu::SeasonShop>();
    card->name = g_boards.loaded && !g_boards.who.name.empty() ? Plain(g_boards.who.name) : online_lobby::ShowableName(SteamName(), "YOU");
    const std::size_t total = now.r.items.size();
    card->looks.assign(total, nullptr);
    card->prices.assign(total, -1);
    card->gifts.assign(total, false);
    card->rarity.assign(total, 0u);
    card->goals.assign(total, -1.0f);
    card->pins.assign(total, false);
    const auto resolve = [&](rm::season::Look look) {
        if (g_season.state) look.tier = g_season.state->tier;
        return std::make_shared<const namelook::Look>(namelook::Resolve(*g_season.catalogue, look));
    };
    const bool cardTab = now.r.tab == wardrobe::kNameCard || now.r.tab == wardrobe::kOutfits;
    for (std::size_t i = 0; i < total && i < now.r.looks.size(); ++i) {
        const int li = now.r.looks[i];
        if (li < 0) {
            if (cardTab) card->looks[i] = g_season.shown;
            continue;
        }
        card->rarity[i] = now.in.looks[static_cast<std::size_t>(li)].good.square.rarity;
        const rm::season::Look& look = now.looks[static_cast<std::size_t>(li)];
        if (!look.Plain()) card->looks[i] = resolve(look);
    }
    card->linked = g_season.state && g_season.state->linked;
    return card;
}

void WardrobeScreen(rm::RunController& run, nativemenu::Screen& screen) {
    screen.panel = nativemenu::Panel::Shop;
    screen.header = "WARDROBE";
    const WardrobeNow now = WardrobeShelfNow(run);
    screen.items = now.r.items;
    g_wardrobe.shown.clear();
    for (const nativemenu::Item& item : screen.items) g_wardrobe.shown.push_back(item.key);
    nativemenu::ShopShelf shelf = now.r.shelf;
    shelf.portrait = SelectedPortrait(run);
    shelf.back = g_wardrobe.fromShop ? "Back" : "Back to the slots";
    screen.shop = std::make_shared<const nativemenu::ShopShelf>(std::move(shelf));
    screen.season = WardrobeSeasonCard(now);
    screen.motion = "wardrobe/" + now.r.tab + "/" + now.r.open;  // the squares rise again for another slot
    const std::string open = wardrobe::SlotKey(now.r.open);
    const bool focusHere = !g_wardrobe.focus.empty() &&
                           std::any_of(screen.items.begin(), screen.items.end(), [&](const nativemenu::Item& i) { return i.key == g_wardrobe.focus; });
    screen.focus = focusHere ? g_wardrobe.focus : open;
    screen.backPress = true;   // B from a look: back to its slot
    screen.restPress = true;   // the cursor resting: NEW goes, the slot under it opens
    screen.empty_help = now.r.shelf.empty;
    if (g_season.catalogue) AskSeason(Now());  // the season's state once a minute while it is open
}

// OUTFITS: what is worn now, kept in outfit `n`.
void SaveOutfit(rm::RunController& run, int n) {
    wardrobe::Outfit o;
    o.saved = true;
    SeasonResolveShown(true);
    const rm::season::Look& shown = g_season.shownLook;
    o.plate = shown.plate;
    o.title = shown.title;
    o.badge = shown.badge;
    o.colour = shown.colour;
    o.name = Upper(ShownTitleText(run));
    o.season = g_season.state && g_season.state->in_season;  // not known yet: putting it on leaves the season's pieces alone
    if (o.season) o.finishes = g_season.state->look.finishes;
    for (const auto& [gun, serial] : run.profile().crates.worn) o.drops.push_back(serial);
    std::sort(o.drops.begin(), o.drops.end());
    o.taunts = run.profile().crates.taunts;
    o.clear = run.profile().crates.pose;
    WardrobeOutfits()[static_cast<std::size_t>(n)] = std::move(o);
    SaveWardrobeOutfits();
    RM_LOGI("wardrobe: outfit %d saved (%s)", n + 1, g_wardrobe.outfits[static_cast<std::size_t>(n)].name.c_str());
}

// OUTFITS: outfit `n` put on, piece by piece; the season's pieces go to the server one call at a time (g_season.queued). The words.
std::string PutOnOutfit(rm::RunController& run, int n) {
    using rm::season::Kind;
    const wardrobe::Outfit o = WardrobeOutfits()[static_cast<std::size_t>(n)];
    if (!o.saved) return "EMPTY.";
    g_crates.samples.on.clear();
    int queued = 0;
    g_season.queued.clear();  // an earlier outfit's pieces still waiting: this one's instead
    const bool inSeason = g_season.state && g_season.state->in_season && SeasonBlocked().empty() && o.season;
    const auto queue = [&](const std::string& kind, const std::string& item, const std::string& body) {
        g_season.queued.push_back({kind, item, wardrobe::kPutOnKey + std::to_string(n), body});
        ++queued;
    };
    // The name card, slot by slot: the crate's, the achievement's or the season's look, or none.
    if (g_season.catalogue) {
        SeasonResolveShown(true);
        const rm::achievements::Catalogue* ach = run.AchievementCatalogue();
        for (const auto& [k, want] : {std::pair<Kind, std::string>{Kind::Plate, o.plate},
                                      {Kind::Title, o.title},
                                      {Kind::Badge, o.badge},
                                      {Kind::Colour, o.colour}}) {
            if (LookSlot(g_season.shownLook, k) == want) continue;
            const std::string seasonNow = g_season.state ? LookSlot(g_season.state->look, k) : std::string();
            if (want.empty()) {
                run.ClearCrateLook(k);
                run.ClearAchievementLook(k);
                if (inSeason && !seasonNow.empty()) queue("equip", "", rm::season::EquipBody(g_boards.who, k, ""));
            } else if (g_crates.cat && rm::crates::IsLookId(want)) {
                if (LookSlot(CrateLookWorn(), k) != want) run.WearCrateLook(*g_crates.cat, want, CratesEverything());
                run.ClearAchievementLook(k);
            } else if (ach != nullptr && rm::looks::IsLook(*ach, want)) {
                if (LookSlot(AchievementLookWorn(), k) != want) run.WearAchievementLook(want, AchievementLooksEverything());
                run.ClearCrateLook(k);
            } else {
                run.ClearCrateLook(k);
                run.ClearAchievementLook(k);
                if (inSeason && g_season.state->Owns(want) && seasonNow != want) queue("equip", want, rm::season::EquipBody(g_boards.who, k, want));
            }
        }
        AchievementLooksChanged();
    }
    // The gun finishes: the crates' worn as saved (the others off), the season's as saved.
    if (g_crates.cat) {
        for (const rm::crates::Gun& gun : g_crates.cat->guns) {
            std::int64_t want = 0;
            for (const std::int64_t s : o.drops) {
                const rm::CrateDrop* d = rm::crates::FindDrop(run.profile(), s);
                if (d != nullptr && d->gun == gun.id) want = s;
            }
            const rm::CrateDrop* on = rm::crates::WornOn(run.profile(), gun.id);
            if ((on != nullptr ? on->serial : 0) == want) continue;
            if (want > 0) (void)run.WearCrateDrop(*g_crates.cat, want);
            else TakeCrateDropOff(gun.item);
        }
    }
    if (inSeason && g_season.catalogue) {
        for (const rm::season::GunDef& gun : g_season.catalogue->guns) {
            std::string want;
            for (const std::string& f : o.finishes) {
                const rm::season::Item* it = g_season.catalogue->Find(f);
                if (it != nullptr && it->gun == gun.id && g_season.state->Owns(f)) want = f;
            }
            if (rm::season::FinishOn(*g_season.catalogue, g_season.state->look, gun.id) != want)
                queue("equip", want, rm::season::EquipFinishBody(g_boards.who, gun.id, want));
        }
    }
    // The taunt set and the stage clear's pick.
    if (g_crates.cat) {
        for (int t = 0; t < rm::crates::kTauntSlots; ++t) {
            const std::string& want = o.taunts[static_cast<std::size_t>(t)];
            if (want.empty()) run.ClearTauntSlot(t);
            else Report(run.SetTauntSlot(*g_crates.cat, t, want, CratesEverything()), ("outfit taunt " + want).c_str());
        }
        Report(run.SetClearPose(*g_crates.cat, o.clear, CratesEverything()), "outfit stage clear");
    }
    RM_LOGI("wardrobe: outfit %d put on (%d season piece(s) to the server)", n + 1, queued);
    return queued > 0 ? "PUTTING IT ON: THE SEASON'S PIECES GO ONE AFTER ANOTHER." : "WEARING IT.";
}

// The SHOP's A on a look it owns (w-shop "jump"): where the WARDROBE opens on it; none for anything else.
struct WardrobeJump {
    std::string tab, open, focus;
};
std::optional<WardrobeJump> WardrobeJumpFor(const rm::RunController& run, const std::string& key) {
    using rm::season::Kind;
    if (key.rfind(seasonmenus::kItemKey, 0) == 0 && g_season.catalogue && g_season.state && g_season.state->in_season) {
        const std::string id = seasonmenus::ItemOfKey(key);
        const rm::season::Item* it = g_season.catalogue->Find(id);
        if (it == nullptr || !g_season.state->Owns(id)) return std::nullopt;
        const std::string wear = seasonmenus::kWearKey + id;
        switch (it->kind) {
            case Kind::Plate: return WardrobeJump{wardrobe::kNameCard, wardrobe::kBackground, wear};
            case Kind::Title: return WardrobeJump{wardrobe::kNameCard, wardrobe::kTitle, wear};
            case Kind::Badge: return WardrobeJump{wardrobe::kNameCard, wardrobe::kIcon, wear};
            case Kind::Colour: return WardrobeJump{wardrobe::kNameCard, wardrobe::kColour, wear};
            case Kind::Set: return WardrobeJump{wardrobe::kNameCard, wardrobe::kBackground, ""};
            case Kind::Album: return WardrobeJump{wardrobe::kHeard, wardrobe::kMusicSlot, ""};
            case Kind::Finish: {
                const rm::season::GunDef* gun = g_season.catalogue->FindGun(it->gun);
                if (gun == nullptr) return std::nullopt;
                return WardrobeJump{wardrobe::kGuns, wardrobe::kGunSlot + std::to_string(gun->item), wear};
            }
        }
        return std::nullopt;
    }
    if (key.rfind(cratemenus::kPoseKey, 0) == 0 && g_crates.cat) {
        const std::string id = key.substr(std::string(cratemenus::kPoseKey).size());
        if (!rm::crates::TauntOwned(*g_crates.cat, run.profile(), id, CratesEverything())) return std::nullopt;
        int slot = 0;
        const rm::crates::TauntSet set = rm::crates::WornTaunts(*g_crates.cat, run.profile(), CratesEverything());
        for (int i = 0; i < rm::crates::kTauntSlots; ++i)
            if (set[static_cast<std::size_t>(i)] == id) slot = i;
        return WardrobeJump{wardrobe::kTaunts, wardrobe::kTauntSlot + std::to_string(slot), cratemenus::kTauntKey + id};
    }
    if (key.rfind("voice/", 0) == 0) {
        const rm::voices::Pack* p = voiceout::Packs().Find(key.substr(6));
        if (p == nullptr || !rm::voices::Owns(*p, OwnedVoices(), g->settings.everythingUnlocked)) return std::nullopt;
        return WardrobeJump{wardrobe::kHeard, p->kind == rm::voices::Kind::Merchant ? wardrobe::kMerchant : wardrobe::kAnnouncer, key};
    }
    if (key.rfind("album/", 0) == 0) {
        if (OwnedAlbums().count(key.substr(6)) == 0) return std::nullopt;
        return WardrobeJump{wardrobe::kHeard, wardrobe::kMusicSlot, key};
    }
    return std::nullopt;
}

// A owned voice put in use (the SHOP buys one in use at once; here A puts one back in use).
bool UseVoice(const std::string& id, const char* where) {
    const rm::voices::Pack* pack = voiceout::Packs().Find(id);
    if (pack == nullptr || !rm::voices::Owns(*pack, OwnedVoices(), g->settings.everythingUnlocked)) return false;
    (pack->kind == rm::voices::Kind::Merchant ? g->settings.voiceMerchant : g->settings.voiceAnnouncer) = pack->id;
    if (!SaveMenuSettings(g->paths, g->settings))
        RM_LOGW("menu settings: could not save %s", rm::PathText(g->paths.dataDir / L"menu_settings.json").c_str());
    RM_LOGI("voices: %s in use (%s)", pack->id.c_str(), where);
    DriveVoices(Now());
    voiceout::Preview(pack->id);
    return true;
}

// A on the WARDROBE: a slot opens its looks (the cursor on the first, the worn one); a look is worn, put in use, switched on.
nativemenu::Decision WardrobeDecide(rm::RunController& run, int index) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    const WardrobeNow now = WardrobeShelfNow(run);
    const int at = WardrobeIndexNow(now, index);
    if (at < 0) return d;
    const std::string key = now.r.items[static_cast<std::size_t>(at)].key;
    d.focus = key;
    const auto say = [&](std::string note) {
        g_wardrobe.note = std::move(note);
        g_wardrobe.noteKey = key;
        d.outcome = Outcome::Refresh;
    };
    if (const std::string slot = wardrobe::SlotOfKey(key); !slot.empty()) {
        const bool changed = g_wardrobe.open != slot;
        g_wardrobe.open = slot;
        if (const int t = wardrobe::NumberAfter(slot, wardrobe::kTauntSlot); t >= 0) g_crates.tauntSlot = t;
        const WardrobeNow after = WardrobeShelfNow(run);
        const std::size_t first = after.r.shelf.strip.size();
        if (after.r.items.size() <= first) {
            // Nothing fits it yet (its help says where they come from): open, the cursor stays on it.
            d.outcome = changed ? Outcome::Refresh : Outcome::Denied;
            return d;
        }
        d.outcome = Outcome::Refresh;
        d.focus = after.r.items[first].key;
        return d;
    }
    if (key == seasonmenus::kNoBannerKey || key.rfind(wardrobe::kPieceKey, 0) == 0) return d;  // a note, a piece: A does nothing
    MarkWardrobeSeen(run, key);
    if (key.rfind(seasonmenus::kWearKey, 0) == 0) return SeasonDecide(key, seasonmenus::ItemOfKey(key));
    if (key.starts_with(review::kPrefix) || key.rfind(cratemenus::kDropKey, 0) == 0 || key.rfind(cratemenus::kTauntKey, 0) == 0) {
        d = CrateShopDecide(run, key);
        d.focus = key;
        return d;
    }
    if (key.rfind(cratemenus::kClearPickKey, 0) == 0 && g_crates.cat) {
        const std::string id = key.substr(std::string(cratemenus::kClearPickKey).size());
        const rm::Status st = run.SetClearPose(*g_crates.cat, id == rm::crates::kOwnTaunt ? std::string() : id, CratesEverything());
        Report(st, "wardrobe stage clear");
        g_crates.noteKey = key;
        g_crates.note = st.ok() ? "AT THE STAGE CLEAR: " + cratemenus::TauntLabel(*g_crates.cat, id, Plain) + "." : "NOT CHANGED: " + Upper(st.message) + ".";
        if (st.ok()) RM_LOGI("taunts: the stage clear plays %s", id.c_str());
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (key.rfind("voice/", 0) == 0) {
        if (!UseVoice(key.substr(6), "the WARDROBE")) {
            d.outcome = Outcome::Denied;
            return d;
        }
        say("IN USE.");
        return d;
    }
    if (key.rfind("album/", 0) == 0) {
        const rm::StringSet owned = OwnedAlbums();
        rm::music::Selection on = PlayingSelection(owned);
        if (!rm::music::Toggle(on, key.substr(6), g->albums, owned)) {
            d.outcome = Outcome::Denied;  // the last one on stays
            return d;
        }
        SaveMusicSelection(on, "the WARDROBE");
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (const int n = wardrobe::NumberAfter(key, wardrobe::kPutOnKey); n >= 0 && n < wardrobe::kOutfitCount) {
        say(PutOnOutfit(run, n));
        return d;
    }
    if (const int n = wardrobe::NumberAfter(key, wardrobe::kSaveKey); n >= 0 && n < wardrobe::kOutfitCount) {
        // A saved one is saved over on the second press within five seconds.
        if (WardrobeOutfits()[static_cast<std::size_t>(n)].saved && (g_wardrobe.saveArmed != n || Now() - g_wardrobe.saveArmedAt > 5.0)) {
            g_wardrobe.saveArmed = n;
            g_wardrobe.saveArmedAt = Now();
            say("PRESS AGAIN TO SAVE WHAT YOU WEAR OVER OUTFIT " + std::to_string(n + 1) + ".");
            return d;
        }
        g_wardrobe.saveArmed = -1;
        SaveOutfit(run, n);
        say("SAVED: OUTFIT " + std::to_string(n + 1) + " IS WHAT YOU WEAR NOW.");
        d.focus = wardrobe::kPutOnKey + std::to_string(n);
        g_wardrobe.noteKey = d.focus;  // the note where the cursor goes
        return d;
    }
    d.outcome = Outcome::Denied;
    return d;
}

// The WARDROBE's own buttons: LB and RB (a tab clicked) the tabs; B from a look back to its slot (from the SHOP: back to it); the
// cursor resting (REST) opens the slot under it and takes a look's NEW off; X empties a taunt slot, saves an outfit, scraps a crate
// finish (twice); Y lets a voice speak.
nativemenu::Decision WardrobePress(rm::RunController& run, const std::string& button, int index) {
    using nativemenu::Outcome;
    nativemenu::Decision d;
    const WardrobeNow now = WardrobeShelfNow(run);
    if (button == "LB" || button == "RB" || button.rfind("TAB:", 0) == 0) {
        const auto& tabs = now.r.shelf.tabs;
        if (tabs.empty()) return d;
        int tab = now.r.shelf.tab;
        if (button.rfind("TAB:", 0) == 0) tab = std::atoi(button.c_str() + 4);
        else tab += button == "RB" ? 1 : -1;
        const int n = static_cast<int>(tabs.size());
        tab = ((tab % n) + n) % n;
        g_wardrobe.tab = tabs[static_cast<std::size_t>(tab)].name;
        g_wardrobe.open.clear();
        g_wardrobe.note.clear();
        g_wardrobe.saveArmed = -1;
        const WardrobeNow after = WardrobeShelfNow(run);
        RM_LOGI("wardrobe: %s", after.r.tab.c_str());
        d.outcome = Outcome::Refresh;
        d.focus = after.r.items.empty() ? std::string() : after.r.items.front().key;
        return d;
    }
    const int at = WardrobeIndexNow(now, index);
    if (at < 0) return d;
    const std::string key = now.r.items[static_cast<std::size_t>(at)].key;
    const std::string slot = wardrobe::SlotOfKey(key);
    if (button == "BACK") {
        if (!slot.empty()) return d;  // the usual back: the main menu (or the SHOP that opened it)
        if (g_wardrobe.fromShop) {
            d.outcome = Outcome::Back;
            return d;
        }
        d.outcome = Outcome::Refresh;
        d.focus = wardrobe::SlotKey(now.r.open);
        return d;
    }
    if (button == "REST") {
        if (!slot.empty()) {
            if (slot == now.r.open) return d;
            g_wardrobe.open = slot;
            if (const int t = wardrobe::NumberAfter(slot, wardrobe::kTauntSlot); t >= 0) g_crates.tauntSlot = t;
            d.outcome = Outcome::Refresh;
            return d;
        }
        if (MarkWardrobeSeen(run, key)) d.outcome = Outcome::Refresh;
        return d;
    }
    d.focus = key;
    if (button == "X") {
        if (const int t = wardrobe::NumberAfter(slot, wardrobe::kTauntSlot); t >= 0) {
            (void)CrateShopPress(run, cratemenus::kTauntSlotKey + std::to_string(t));
            d.outcome = Outcome::Refresh;
            return d;
        }
        if (const int n = wardrobe::NumberAfter(slot, wardrobe::kOutfitSlot); n >= 0 && n < wardrobe::kOutfitCount) {
            g_wardrobe.open = slot;
            const bool saved = WardrobeOutfits()[static_cast<std::size_t>(n)].saved;
            g_wardrobe.noteKey = key;
            if (saved && (g_wardrobe.saveArmed != n || Now() - g_wardrobe.saveArmedAt > 5.0)) {
                g_wardrobe.saveArmed = n;
                g_wardrobe.saveArmedAt = Now();
                g_wardrobe.note = "X AGAIN TO SAVE WHAT YOU WEAR OVER OUTFIT " + std::to_string(n + 1) + ".";
            } else {
                g_wardrobe.saveArmed = -1;
                SaveOutfit(run, n);
                g_wardrobe.note = "SAVED: OUTFIT " + std::to_string(n + 1) + " IS WHAT YOU WEAR NOW.";
            }
            d.outcome = Outcome::Refresh;
            return d;
        }
        if (key.rfind(cratemenus::kDropKey, 0) == 0) {
            d = CrateShopPress(run, key);
            return d;
        }
        d.outcome = Outcome::Denied;
        return d;
    }
    if (button == "Y" && key.rfind("voice/", 0) == 0) {
        voiceout::Preview(key.substr(6));
        d.outcome = Outcome::Refresh;
        return d;
    }
    if (button == "X" || button == "Y") d.outcome = Outcome::Denied;
    return d;
}

// The main menu's WARDROBE row (q-row "do"): the title worn and how many looks are NEW.
std::string WardrobeRowDetail(rm::RunController& run, int* fresh) {
    const WardrobeNow now = WardrobeShelfNow(run);
    if (fresh != nullptr) *fresh = now.r.fresh;
    std::string title = Upper(ShownTitleText(run));
    if (title.empty()) title = "NO TITLE";
    return now.r.fresh > 0 ? title + "  \xC2\xB7  " + std::to_string(now.r.fresh) + " NEW" : title;
}
