// Project Bingo online (2026-12-25, desk project-bingo-online; the user's answers on https://claude.ai/artifact/P2KyJvVkshUvBDksrEDrPa):
// Los Iluminados, the Bella Sisters and El Gigante in an online run, "only what both PCs run". Part of mod.cpp, after
// project_bingo_runtime.inc; the plain rules are online_bingo.h's. Every line it logs begins "online bingo:".
// - each PC's word (OnlineBingoHere: its version and the parts it may run online) in the lobby, the partner's as read there;
// - the host's run plans what both run (OnlineBingoParts, HostSession::SetProjectBingo), El Gigante among its boss arenas;
// - before each arena both PCs read its part into memory (ReadyOnlineBingoHost, DriveOnlineBingoGuest), the guest's pulse says
//   what it holds (TickOnlineEnemyLoads), and the host makes one of its enemies as the mod's own class only once the guest's PC
//   holds it (OnlineBingoGate); else the plain one, or none, with a toast naming the PC;
// - the host's enemy crosses in RE5's own message with the mod's class id (director.cpp's event 6 patch); the guest's receiver
//   makes the mod's class for it (OnlineBingoResolve) and takes a Zealot's weapon back (OnlineBingoMade);
// - both PCs show solo's banner, KILL FIRST, the Sisters' fury and El Gigante's bar marks.

// ---- each PC's word -------------------------------------------------------------------------------------------------------
online_bingo::Status OnlineBingoHere() {
    static online_bingo::Status last;
    static bool known = false;
    static double at = -100.0;
    const double now = Now();
    if (known && now - at < 2.0 && now >= at) return last;
    at = now;
    online_bingo::Status s;
    if (g->content && g->content->economy().project_bingo.enabled) {
        const std::string name = bingounits::VersionName();
        if (!name.empty()) {
            s.version = name == "?" ? std::string("X") : online_bingo::VersionCode(name);
            std::uint8_t possible = 0;
            for (const std::string_view part : {rm::bingo::kCult, rm::bingo::kSisters, rm::bingo::kGiant})
                if (bingounits::InMemory(part) || bingounits::Possible(part)) possible = static_cast<std::uint8_t>(possible | online_bingo::BitOf(part));
            // Nothing of it crosses without this mod's own class in RE5's enemy message (director.cpp).
            s.parts = director::AnnouncedClassesReady() ? online_bingo::OnlineParts(s.version, possible) : 0;
        }
    }
    if (!known || !(s == last)) {
        RM_LOGI("online bingo: this PC %s", !s.Runs() ? "runs no Project Bingo"
                                                      : ("runs " + s.version + ", online " + online_bingo::Names(s.parts) +
                                                         (director::AnnouncedClassesReady() ? "" : " (the enemy message's class is not this mod's)"))
                                                            .c_str());
    }
    known = true;
    return last = s;
}

// The partner's word as the lobby last had it (nullopt: none read; a malformed one as a version not known).
std::optional<online_bingo::Status> OnlineBingoPartner() {
    const auto text = online_sessions::PartnerBingo();
    if (!text) return std::nullopt;
    return online_bingo::Decode(*text).value_or(online_bingo::Status{"X", 0});
}

// The partner as the toasts name them.
std::string OnlineBingoPartnerName() {
    const std::string name = online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "");
    return name.empty() ? std::string("your partner") : name;
}

// What the host's online run may have (its session's parts): what both PCs run, El Gigante only with the online bosses on.
rm::StringSet OnlineBingoParts() {
    if (netprobe::GroupSize() > 2) return {};  // the optional pack handshake checks one peer
    const online_bingo::Status here = OnlineBingoHere();
    const auto partner = OnlineBingoPartner();
    std::uint8_t bits = partner ? online_bingo::Shared(here, *partner) : 0;
    const bool bosses = g->settings.onlineBosses && g->settings.campaignArenas;
    if (!bosses) bits = static_cast<std::uint8_t>(bits & ~online_bingo::kGiant);
    static std::string told = "-";
    const std::string line = online_bingo::Names(bits) + "|" + online_bingo::Encode(here) + "|" + (partner ? online_bingo::Encode(*partner) : "?");
    if (line != told) {
        told = line;
        RM_LOGI("online bingo: host: this run may have %s (this PC %s, the partner's %s%s)", online_bingo::Names(bits).c_str(),
                here.Runs() ? online_bingo::Encode(here).c_str() : "none", partner ? (partner->Runs() ? online_bingo::Encode(*partner).c_str() : "none") : "not read",
                !bosses && partner && (online_bingo::Shared(here, *partner) & online_bingo::kGiant) ? "; El Gigante waits for the online bosses" : "");
    }
    return online_bingo::Parts(bits);
}

// El Gigante's arena among the online boss arenas (OnlineBossStages): both PCs run his part.
bool OnlineBingoGiantShared() {
    if (netprobe::GroupSize() > 2) return false;
    const auto& pb = g->content->economy().project_bingo;
    if (!pb.enabled || pb.giant.key < 0 || !online_maps::Supported(pb.giant.key)) return false;
    const auto partner = OnlineBingoPartner();
    return partner && (online_bingo::Shared(OnlineBingoHere(), *partner) & online_bingo::kGiant) != 0;
}
bool OnlineBingoGiantKey(int stage) {
    if (!g->content) return false;
    const auto& pb = g->content->economy().project_bingo;
    return pb.enabled && pb.giant.key >= 0 && stage == pb.giant.key;
}

// The lobby's chip (the user's "chips"): "PROJECT BINGO V3", "PROJECT BINGO: NOT THIS RUN", or "" when neither runs it.
std::string OnlineBingoChip(bool host) {
    const online_bingo::Status here = OnlineBingoHere();
    const auto partner = OnlineBingoPartner();
    if (host) return online_bingo::Chip(here, partner);
    if (!partner) return {};  // the host's word not read yet
    return online_bingo::Chip(*partner, here);
}
// The line under a player's card: "V3 READY", or what is missing ("" when neither runs it).
std::string OnlineBingoLine(bool mine) {
    const online_bingo::Status here = OnlineBingoHere();
    const auto partner = OnlineBingoPartner();
    if (mine) return online_bingo::Line(here, partner);
    return partner ? online_bingo::Line(*partner, std::optional<online_bingo::Status>(here)) : std::string();
}

// MOD SETTINGS' PROJECT BINGO row: what it says of the online part ("ONLINE READY (V3)", or why not).
std::string OnlineBingoSettingsLine() {
    const std::string name = bingounits::VersionName();
    if (name.empty()) return {};
    std::uint8_t possible = 0;
    for (const std::string_view part : {rm::bingo::kCult, rm::bingo::kSisters, rm::bingo::kGiant})
        if (bingounits::InMemory(part) || bingounits::Possible(part)) possible = static_cast<std::uint8_t>(possible | online_bingo::BitOf(part));
    if (!director::AnnouncedClassesReady()) return "NOT ONLINE (THIS GAME'S ENEMY MESSAGE IS NOT THE KNOWN ONE)";
    return online_bingo::SettingsOnline(name == "?" ? std::string_view("X") : std::string_view(online_bingo::VersionCode(name)), possible,
                                        bingounits::LargeAddress());
}

// ---- before each arena: its part in memory on both PCs ----------------------------------------------------------------------
// The host's, right before its session begins the arena the vote settled: the part read here (a few seconds, once a session),
// and the run told what may come (RunController::SetBingoReady; a part not ready leaves the arena as the one it took the place of).
void ReadyOnlineBingoHost(online_run::HostSession& session) {
    const std::string part = session.PlannedBingo();
    rm::StringSet ready;
    if (!part.empty()) {
        const bingounits::Ready answer = bingounits::Prepare(part);  // the Zealots among the Majini: the cult's files
        const auto& cfg = g->content->economy().project_bingo;
        const std::string_view files = rm::bingo::FilesOf(part);
        const std::string name = Plain(files == rm::bingo::kCult ? cfg.cult.name : files == rm::bingo::kSisters ? cfg.sisters.name : cfg.giant.name);
        static bool mixTold = false;  // the Zealots among the Majini come to most arenas: their refusal told once a session
        if (answer == bingounits::Ready::Yes) {
            ready.insert(std::string(files));  // the Zealots': the cult's files (RunController::BingoReady)
            RM_LOGI("online bingo: host: %s (%s) is in memory here for the next arena", name.c_str(), part.c_str());
        } else {
            RM_LOGW("online bingo: host: the next arena goes without %s (%s, %d): not in memory on this PC", name.c_str(), part.c_str(), static_cast<int>(answer));
            if (part != rm::bingo::kZealots || !std::exchange(mixTold, true))
                g->toasts.Push(name + " could not come on your PC (" + online_lobby::ShowableName(SteamName(), "the host") + "): this arena is a plain one.");
        }
    }
    session.SetBingoReady(std::move(ready));
}

// ---- the host's spawn of one of its enemies ---------------------------------------------------------------------------------
// Made as the mod's own (`dti`) once the guest's PC holds its part; `wait`: not yet (its PC reads it as the arena begins: up to
// kWaitMost); else plain (`why`).
// (OnlineBingoVerdict: mod.cpp's declarations, for the online combat above.)
OnlineBingoVerdict OnlineBingoGate(std::uint64_t epoch, double now, const std::string& form) {
    constexpr double kWaitMost = 20.0;
    static std::uint64_t seenEpoch = 0;
    static netprobe::ArenaExchangeStatus::LoadSerials serialAtStart{};
    static double firstAsk = 0.0;
    static std::uint8_t held = 0;  // the parts the guest's pulse said it holds this arena: they stay allowed (its later pulses
                                   // may have none, e.g. after a reset; the second read, 2026-12-25: a Nightmare's second giant)
    const std::string_view part = online_bingo::PartOfForm(form);
    const std::uint8_t bit = online_bingo::BitOf(part);
    OnlineBingoVerdict v;
    if (!bit) {
        v.why = "no part of Project Bingo's";
        return v;
    }
    if (!director::AnnouncedClassesReady()) {
        v.why = "RE5's enemy message cannot carry the mod's class on this PC";
        return v;
    }
    if (!bingounits::InMemory(part)) {
        v.why = "not in memory on your PC";
        return v;
    }
    const netprobe::ArenaExchangeStatus status = netprobe::GetArenaExchangeStatus();
    if (seenEpoch != epoch) {
        seenEpoch = epoch;
        serialAtStart = status.loadSerials;
        firstAsk = now;
        held = 0;
    }
    const bool fresh = status.FreshLoadsSince(serialAtStart);
    if (fresh && status.peerLoads) held = static_cast<std::uint8_t>(held | (status.peerLoads->bingo & online_bingo::kAll));
    if ((held & bit) != 0) {
        v.dti = bingounits::ClassOf(form);
        if (v.dti == 0) v.why = "the mod gave no class for it";
        return v;
    }
    if (now - firstAsk < kWaitMost && now >= firstAsk) {
        v.wait = true;
        return v;
    }
    v.why = "not in memory on " + OnlineBingoPartnerName() + "'s PC";
    return v;
}

// A part refused this arena: once an arena, both logs, the host's toast (the guest sees the plain ones).
void OnlineBingoRefused(std::uint64_t epoch, const std::string& form, const std::string& why) {
    static std::set<std::pair<std::uint64_t, std::string>> told;
    const std::string part(online_bingo::PartOfForm(form));
    if (!told.insert({epoch, part}).second) return;
    const auto& cfg = g->content->economy().project_bingo;
    const std::string name = Plain(part == rm::bingo::kCult ? cfg.cult.name : part == rm::bingo::kSisters ? cfg.sisters.name : cfg.giant.name);
    const char* instead = part == rm::bingo::kCult ? "plain Majini in their place" : part == rm::bingo::kSisters ? "the arena goes on without them"
                                                                                                               : "a champion fight instead";
    RM_LOGW("online bingo: host: %s (%s) come as the game's own or not at all: %s; %s", name.c_str(), form.c_str(), why.c_str(), instead);
    // The Zealots among the Majini come to most arenas: their refusal is told once a session (the log says each).
    static bool mixTold = false;
    const bool mix = part == rm::bingo::kCult && !OnlineCultArenaNow();
    if (!mix || !std::exchange(mixTold, true)) g->toasts.Push(name + ": " + why + "; " + instead + ".");
}

// Los Iluminados' own arena now (not the Zealots among the Majini): the host's run built it so (RunController::CultArena);
// the guest's view of this arena named it.
bool OnlineCultArenaNow() {
    if (!OnlineArenaOwnsMatch() || !g->content) return false;
    if (g->onlineWave.isHost) {
        const auto* session = OnlineHostSpecialsSession();
        const auto* run = session != nullptr ? session->controller() : nullptr;
        return run != nullptr && run->CultArena();
    }
    return g_onlineNextExtras && g_onlineNextExtras->stage == host::OnlineStageKey() && (g_onlineNextExtras->extras.bingo & online_bingo::kCult) != 0;
}

// MISSIONARIES online (the "Los Iluminados on every map" workshop, 2026-12-25): this match was Los Iluminados' arena and
// their Zealots were made here as the mod's own (BingoUnitMade).
bool OnlineCultFought() { return g_bingo.generation == g->matchGeneration && g_bingo.cult; }

// A unit of the mod's, just made on the host (RegisterBingo's online twin) or found on the guest (its copy): KILL FIRST, the
// Sisters' fury, El Gigante's fight (the host's) and the arena's words on both PCs.
void BingoUnitMade(std::uintptr_t unit, const std::string& form, bool secondBoss, double now, int health,
                   const rm::RunController::NightmareView* nightmare, bool copy, std::uint16_t netId) {
    ResetBingo();
    const auto& cfg = g->content->economy().project_bingo;
    // NEW on this PC's profile (2026-12-28, desk next-things-for-online p-new), as solo's RegisterBingo: the mod's own units.
    const bool own = bingounits::Profile(unit) != 0;
    if (form == rm::bingo::kZealot || form == rm::bingo::kLeader) {
        g_bingo.zealots[unit] = form == rm::bingo::kLeader;
        NoteBingoMet(cfg.cult.name);
        if (own) NoteNewEnemy("bingo:" + form);
        // The cult's banner and line once their own arena, on both PCs (solo's is its arena's own: BingoArenaBegan); the
        // Zealots among the Majini come with neither.
        static int bannerGeneration = -1;
        if (bannerGeneration != g->matchGeneration && OnlineCultArenaNow()) {
            bannerGeneration = g->matchGeneration;
            g_bingo.cult = true;
            OnlinePickupNotice(Upper(Plain(cfg.cult.name)) + " - MOD BY " + Upper(Plain(cfg.author)), now);
            g->toasts.Push(rm::CultLine(*g->content, host::OnlineStageKey()));
        }
    } else if (form == rm::bingo::kSisterA || form == rm::bingo::kSisterB) {
        const bool first = g_bingo.sisters[0] == 0 && g_bingo.sisters[1] == 0;
        g_bingo.sisters[form == rm::bingo::kSisterA ? 0 : 1] = unit;
        TraitState t;
        if (const auto it = g_traits.find(unit); it != g_traits.end() && !copy) t = it->second;  // the host's break-in's own
        t.name = "Bella Sister";
        t.bornAt = t.lastHurt = now;
        t.remote = copy;
        if (copy) t.netId = netId;
        UnitPosition(unit, t.at);
        g_traits[unit] = std::move(t);
        if (first) {
            g->toasts.Push(cfg.sisters.line);
            NoteBingoMet(cfg.sisters.name);
            if (own) NoteNewEnemy("bingo:sisters");
        }
    } else if (form == rm::bingo::kElGigante) {
        // The Nightmare's second: the host's request says so; the guest's copy, by a giant already standing here this arena (the
        // second read, 2026-12-25: the guest took the second for the first, a second banner and the bar's marks on him).
        const bool second = copy ? g_bingo.generation == g->matchGeneration && g_bingo.giant != 0 && g_bingo.giant != unit && BingoAlive(g_bingo.giant)
                                 : nightmare != nullptr && nightmare->own != nullptr && secondBoss;
        if (second) {
            g_bingo.giant2 = unit;
            if (g_bingo.giant == unit) g_bingo.giant = 0;
        } else {
            g_bingo.giant = unit;
            g->toasts.Push(cfg.giant.line);
            OnlinePickupNotice(Upper(Plain(nightmare != nullptr ? nightmare->name : cfg.giant.name)) + " - MOD BY " + Upper(Plain(cfg.author)), now);
            NoteBingoMet(cfg.giant.name);
            if (own) NoteNewEnemy("bingo:el_gigante");
        }
        bingounits::WatchOnlineGiant(unit, second);
        if (!copy) {
            // His fight's rules as solo's, on the host's unit (the guest's copy follows it; its climbs reach it through the mod's
            // own messages: research/re5-engine-map.md "Project Bingo V3's shared climb").
            bingounits::GiantRules rules;
            rules.maxHp = health;
            rules.shot = cfg.giant.shot_share;
            rules.cut = cfg.giant.cut_share;
            rules.kneel = cfg.giant.kneel_mult;
            rules.retry = cfg.giant.retry_mult;
            rules.parasite = cfg.giant.parasite_hp;
            if (unit == g_bingo.giant2 && nightmare != nullptr && nightmare->own != nullptr) {
                rules.shot = nightmare->own->SecondTuning("shot_share", rules.shot);
                rules.cut = nightmare->own->SecondTuning("cut_share", rules.cut);
            }
            bingounits::GiantBegin(unit, rules);
        }
    }
    static int logged = 0;
    if (logged++ < 40)
        RM_LOGI("online bingo: %s: %s %08X (%s, the mod's profile %d%s)", copy ? "guest" : "host", form.c_str(), static_cast<unsigned>(unit),
                engine::ClassName(unit).c_str(), bingounits::Profile(unit), copy ? (", the host's enemy " + std::to_string(netId)).c_str() : "");
}

// ---- the guest's PC ---------------------------------------------------------------------------------------------------------
// RE5's receiver asks the class of one of the mod's ids (director.cpp's lookup): the mod's own when its part is in memory here,
// else the game's class it is built on (a plain one, as a PC without the mod would have made it).
std::uintptr_t OnlineBingoResolve(std::uint32_t id) {
    const std::string_view form = online_bingo::FormOf(id);
    if (form.empty() || !g->content) return 0;
    const std::string_view part = online_bingo::PartOfForm(form);
    std::uintptr_t dti = bingounits::InMemory(part) ? bingounits::ClassOf(form) : 0;
    const bool own = dti != 0;
    if (!own) {
        const auto& cfg = g->content->economy().project_bingo;
        const std::string& stock = part == rm::bingo::kCult ? cfg.cult.unit_class : part == rm::bingo::kSisters ? cfg.sisters.unit_class : cfg.giant.unit_class;
        dti = director::StockClass(stock.c_str());
    }
    static int logged = 0;
    if (logged++ < 24)
        RM_LOGI("online bingo: guest: the host's %s (class %08X) is made here as %s (%08X)", std::string(form).c_str(), static_cast<unsigned>(id),
                own ? "the mod's own" : "the game's plain one: its part is not in memory on this PC", static_cast<unsigned>(dti));
    return dti;
}

// ... and made it (its fields set, before its first move): a Zealot's weapon back, the unit kept for the tick.
struct GuestBingoUnit {
    std::uintptr_t unit = 0;
    std::string form;
    std::uint16_t netId = 0;
    int generation = -1;
};
std::vector<GuestBingoUnit> g_guestBingoMade;
void OnlineBingoMade(std::uintptr_t unit, std::uint32_t id, const std::uint8_t* packet) {
    const std::string form(online_bingo::FormOf(id));
    std::uint16_t netId = 0;
    if (packet != nullptr) std::memcpy(&netId, packet + 4, sizeof(netId));
    if (unit == 0 || form.empty()) {
        RM_LOGW("online bingo: guest: the host's %s (enemy %u) was not made here", form.empty() ? "?" : form.c_str(), static_cast<unsigned>(netId));
        return;
    }
    const bool own = bingounits::Profile(unit) != 0;
    const auto arm = ReadOr<std::uint32_t>(unit + re5::off::kEnemyArmId, 0);
    // RE5's receiver gave the weapon's low 16 bits the item category 0x70000: the mod's scythe and flail back, or a plain
    // Majini's own weapon on a PC without the mod's Zealot.
    const std::uint32_t want = own ? online_bingo::RestoreArm(arm) : (online_bingo::RestoreArm(arm) != arm ? 0x70100u : arm);
    if (want != arm) (void)SafeStore(unit + re5::off::kEnemyArmId, want);
    g_guestBingoMade.push_back({unit, form, netId, g->matchGeneration});
    static int logged = 0;
    if (logged++ < 24) {
        char weapon[48] = "";
        if (want != arm) std::snprintf(weapon, sizeof(weapon), ", its weapon %08X -> %08X", static_cast<unsigned>(arm), static_cast<unsigned>(want));
        RM_LOGI("online bingo: guest: the host's %s (enemy %u) is unit %08X here, %s%s", form.c_str(), static_cast<unsigned>(netId),
                static_cast<unsigned>(unit), own ? "the mod's own" : "a plain one", weapon);
    }
}

// The guest's each tick of an online arena: its part read for the arena the host's view named (once its stage is here), and
// the mod's units made since registered for KILL FIRST, the Sisters' fury and the arena's words.
void DriveOnlineBingoGuest(double now) {
    if (!OnlineArenaOwnsMatch() || g->onlineWave.isHost || !g->content) {
        g_guestBingoMade.clear();
        return;
    }
    // Its part, as the host's view of the next arena named it, once that stage is the one loaded (solo reads it there too).
    static std::uint64_t readyFor = 0;
    if (g_onlineNextExtras && g_onlineNextExtras->extras.bingo && g_onlineNextExtras->epoch != readyFor &&
        g_onlineNextExtras->stage == host::OnlineStageKey() && g->match.inMatch) {
        readyFor = g_onlineNextExtras->epoch;
        for (const std::uint8_t bit : {online_bingo::kCult, online_bingo::kSisters, online_bingo::kGiant, online_bingo::kZealots}) {
            if (!(g_onlineNextExtras->extras.bingo & bit)) continue;
            const std::string_view part = online_bingo::PartOf(bit);
            const bingounits::Ready answer = bingounits::Prepare(part);  // the Zealots among the Majini: the cult's files
            static bool mixTold = false;  // the Zealots among the Majini come to most arenas: their refusal told once a session
            if (answer == bingounits::Ready::Yes) {
                RM_LOGI("online bingo: guest: %s is in memory here for this arena", std::string(part).c_str());
            } else {
                RM_LOGW("online bingo: guest: %s could not be read here (%d): the host makes plain ones", std::string(part).c_str(), static_cast<int>(answer));
                if (bit != online_bingo::kZealots || !std::exchange(mixTold, true))
                    g->toasts.Push("Project Bingo could not come on your PC this arena (MOD SETTINGS says more).");
            }
        }
    }
    if (g_guestBingoMade.empty()) return;
    std::vector<GuestBingoUnit> made;
    made.swap(g_guestBingoMade);
    for (const GuestBingoUnit& u : made) {
        if (u.generation != g->matchGeneration || bingounits::Profile(u.unit) == 0) continue;  // a plain one: nothing of the mod's
        BingoUnitMade(u.unit, u.form, false, now, 0, nullptr, true, u.netId);
    }
}

// El Gigante's bar marks on both PCs online (the host's health over his bar): his rules' marks from the config.
std::array<float, 4> OnlineGiantMarks() {
    const auto& cfg = g->content->economy().project_bingo.giant;
    return bingocuts::Marks(bingocuts::Rules{cfg.hp, cfg.shot_share, cfg.cut_share, cfg.kneel_mult, cfg.retry_mult, cfg.parasite_hp});
}

bool OnlineGiantStanding() {
    return OnlineArenaOwnsMatch() && g_bingo.generation == g->matchGeneration && g_bingo.giant != 0 && BingoAlive(g_bingo.giant);
}

// V3 can take the physical button even when RE5 never shows its contextual action. Draw the
// local cue independently of the optional info panel. No second input handler or network claim.
void DrawOnlineGiantPrompt() {
    using bingoprompt::Cue;
    if (g_bingo.prompt == Cue::None || g_bingo.generation != g->matchGeneration || !g->match.inMatch ||
        g->onlineWave.displayPhase != 1 || !OnlineArenaOwnsMatch() || matchui::IsOpen() || GamePaused() ||
        ItemScreenOpen() || overlay::IsFocused() || mapeditor::Open()) return;
    HudCanvas c;
    if (!HudCanvasNow(c)) return;
    const bool connected = XInputConnected(0) || XInputConnected(1) || XInputConnected(2) || XInputConnected(3);
    const bool pad = guncells::HandsOf(g_handDevices[0], connected) == guncells::Hands::Pad;
    const char* label = bingoprompt::Label(g_bingo.prompt, pad);
    const bool approach = g_bingo.prompt == Cue::Approach;
    const hudlayout::Module m{true, hudlayout::Anchor::BottomCenter, 0.0f, 148.0f};
    DrawHudModule(c, m, 1.0f, 1.0f, [&](const HudPen& p, ImVec2) {
        const float size = approach ? 16.0f : 23.0f;
        const float w = HudPen::W(p.value, size, label) + 32.0f;
        p.Slab(0, 0, w, size + 14.0f, kHudSlab, 6.0f);
        p.Text(p.value, size, 16.0f, 6.0f, approach ? kHudWhite : kHudGold, label);
        return ImVec2(w, size + 14.0f);
    });
    if (g_bingo.shown != g_bingo.prompt) {
        g_bingo.shown = g_bingo.prompt;
        RM_LOGI("online bingo: %s: El Gigante QTE shown for local slot %d: %s", g->onlineWave.isHost ? "host" : "guest",
                g_bingo.promptSlot, label);
    }
}

std::uint8_t OnlineGiantRiders() { return g_bingo.generation == g->matchGeneration ? g_bingo.riders : 0; }
// The two seats' RE5 player slots (the host's, the guest's) as game work has them now; nullopt when not a two-player match.
std::optional<std::pair<int, int>> OnlineSeatSlots() {
    const auto work = engine::ReadGameWork();
    if (!work || !work->object) return std::nullopt;
    const bool host = netprobe::GetArenaExchangeStatus().localIsHost;
    const auto seats = online_costume::SeatsAtSetupIn([&](std::size_t offset) { return ReadOr<int>(work->object + offset, -1); }, host);
    if (!seats.ok) return std::nullopt;
    return host ? std::pair<int, int>{seats.local, seats.partner} : std::pair<int, int>{seats.partner, seats.local};
}
online_bingo::Climbers OnlineGiantClimbers() {
    const auto slots = OnlineSeatSlots();
    return slots ? online_bingo::ClimbersOf(OnlineGiantRiders(), slots->first, slots->second) : online_bingo::Climbers{};
}
bool OnlineGiantBothClimbed() {
    const online_bingo::Climbers c = OnlineGiantClimbers();
    return c.host && c.guest;
}

void InstallOnlineBingo() {
    director::SetAnnouncedClasses({&OnlineBingoResolve, &OnlineBingoMade});
}
