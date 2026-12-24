// ---- Night and fog (rm/map_looks.h; the New Maps and Arenas workshop, 2026-12-15) ---------------------------------------
// The look a run's map is planned in, over the stage from the moment its match is there until that match ends (scene_look.h
// lays it over the game's own light). Solo and split screen: the run's. Online: the host's run's, which its heartbeat names
// (ArenaSnapshot::look), so both PCs dress the stage alike. Included by mod.cpp after yard_edge_drive.inc.

struct MapLook {
    int generation = -1;      // the match `id` is for
    double since = 0.0;       // ... seen first
    std::string id;           // the arena's look ("": its map as it is)
    std::uint64_t epoch = 0;  // online: the arena `id` is for
    bool preparing = false;   // ... told while the match's first arena was still being prepared
    std::string test;         // the Tester's or the dev command's pick instead, for this match: a look's id, kMapLookOff; "" none
    std::optional<rm::EconomyConfig::MapLooks::Look> tuned;  // dev "look": that look with other numbers
    std::string shown;        // what scene_look was told
    int shownMap = -1;        // ... on this map (its dim)
    std::uint32_t serial = 0, told = 0;  // a tuned look's changes
};
MapLook g_mapLook;
constexpr const char* kMapLookOff = "off";

const rm::EconomyConfig::MapLooks& MapLooks() { return g->content->economy().map_looks; }

// The map a look is dimmed on (economy.json map_looks' "dim"): online the arena's (the online key is maps.json's: Duo 0..7,
// campaign areas 100 and up; CurrentMapKey is the last solo run's there), else the run's.
int LookMapKey() { return OnlineArenaOwnsMatch() ? host::OnlineStageKey() : CurrentMapKey(); }

std::string MapLookLine(const std::string& id) {
    const auto* look = MapLooks().Find(id);
    return look != nullptr ? look->line : std::string();
}

// This match's arena's look, kept once its fight is over (the next arena's is already planned then).
void LookFromRun() {
    const bool online = OnlineArenaOwnsMatch();
    const auto take = [&](const rm::EconomyConfig::MapLooks::Look* look) {
        const std::string id = look != nullptr ? look->id : std::string();
        if (id == g_mapLook.id) return;
        g_mapLook.id = id;
        // Online the arena's map is the one its startup bound (CurrentMap() is the last solo run's override there: it named
        // Civilian Checkpoint for Public Assembly, 2026-12-24).
        const bool bound = online && g_onlineStageStartup && g_onlineStageStartup->epoch;
        const rm::MapDef* map = !online ? CurrentMap() : bound ? g->content->FindMapByStage(g_onlineStageStartup->stage) : nullptr;
        RM_LOGI("map look: %s%s: %s", online ? "online, " : "",
                map ? map->id.c_str() : online && !bound ? "the arena's map (not bound yet)" : "this stage", id.empty() ? "the map's own" : id.c_str());
        if (online && look != nullptr) g->toasts.Push(Plain(look->line));  // solo's is in the arena's start line
    };
    if (online) {
        const auto exchange = netprobe::GetArenaExchangeStatus();
        if (!exchange.hasSnapshot || !netprobe::arena_wire::SaysLook(exchange.snapshot, g_mapLook.epoch)) return;
        if (g_mapLook.epoch == 0) g_mapLook.preparing = exchange.snapshot.phase == netprobe::ArenaPhase::Preparing;
        g_mapLook.epoch = exchange.snapshot.epoch;
        take(scenelook::FromCode(MapLooks(), exchange.snapshot.look));
        return;
    }
    rm::RunController& run = *g->run;
    if (IsOnlineMercenaries() || !run.HasActiveRun()) return;
    static int planned = -1;
    const bool fresh = planned != g->matchGeneration;
    if (!fresh && run.phase() != rm::Phase::ArenaActive) return;
    planned = g->matchGeneration;
    take(CurrentMapKey() == run.PlannedMapKey() ? run.PlannedLook() : nullptr);
}

void DriveMapLook(double now) {
    if (!g->match.inMatch) {
        if (!g_mapLook.shown.empty()) RM_LOGI("map look: the match is over, the game's own light again");
        if (g_mapLook.generation != -1) g_mapLook = {};
        scenelook::Set(nullptr, 0.0);
        nightsky::Want({});
        scenelook::Settle();
        return;
    }
    if (g_mapLook.generation != g->matchGeneration) {
        g_mapLook = {};
        g_mapLook.generation = g->matchGeneration;
        g_mapLook.since = now;
    }
    LookFromRun();
    const std::string want = g_mapLook.test == kMapLookOff ? std::string() : !g_mapLook.test.empty() ? g_mapLook.test : g_mapLook.id;
    const int map = LookMapKey();
    if (want != g_mapLook.shown || g_mapLook.serial != g_mapLook.told || (!want.empty() && map != g_mapLook.shownMap)) {
        g_mapLook.shown = want;
        g_mapLook.shownMap = map;
        g_mapLook.told = g_mapLook.serial;
        const auto* found = g_mapLook.tuned && g_mapLook.tuned->id == want ? &*g_mapLook.tuned : MapLooks().Find(want);
        // On this map: darker after the exposure where economy.json dims it (the Checkpoint's baked daylight).
        std::optional<rm::EconomyConfig::MapLooks::Look> look;
        if (found != nullptr) {
            look = scenelook::OnMap(*found, map);
            if (found->DimOn(map) != 1.0) RM_LOGI("map look: %s on map %d, dimmed x%.2f after the exposure", found->id.c_str(), map, found->DimOn(map));
        }
        // With the stage itself at the match's start (behind its loading card; online, while its first arena is prepared),
        // else over a second.
        scenelook::Set(look ? &*look : nullptr, now - g_mapLook.since < 1.5 || g_mapLook.preparing ? 0.0 : 1.0);
        nightsky::Want(look ? look->id : std::string());  // its own sky, when look_skies.json gives it one
        g_mapLook.preparing = false;
    }
    scenelook::Settle();
}

// Whether the stage looks other than its map's own (map_picture.h takes no picture of it).
bool MapLookOn() { return !g_mapLook.shown.empty(); }
// The look of the arena fought here, by name, for the online vote's road so far ("" its map as it is).
std::string MapLookFought() {
    const auto* look = MapLooks().Find(g_mapLook.id);
    return look != nullptr ? Plain(look->name) : std::string();
}

// The Tester's LOOK: the arena's own, each look, none, and round again.
std::string MapLookName() {
    const std::string& t = g_mapLook.test;
    if (t == kMapLookOff) return "OFF";
    if (const auto* look = MapLooks().Find(t.empty() ? g_mapLook.id : t)) return Upper(Plain(look->name)) + (t.empty() ? " (THE RUN'S)" : "");
    return "THE MAP'S OWN";
}
void NextMapLook() {
    const auto& looks = MapLooks().looks;
    std::size_t at = 0;
    while (at < looks.size() && looks[at].id != g_mapLook.test) ++at;
    g_mapLook.tuned.reset();
    ++g_mapLook.serial;
    if (g_mapLook.test == kMapLookOff) g_mapLook.test.clear();
    else if (g_mapLook.test.empty()) g_mapLook.test = looks.empty() ? kMapLookOff : looks.front().id;
    else g_mapLook.test = at + 1 < looks.size() ? looks[at + 1].id : kMapLookOff;
    RM_LOGI("tester: the map's look: %s", g_mapLook.test.empty() ? "the run's" : g_mapLook.test.c_str());
}

// Dev "look run|off|<id> [name=value ...]": this match's look and, over economy.json's numbers, light, least, saturation,
// start, end, most, share, floor, dim (this map's), and tint or color as r,g,b. The numbers stay for the next call until
// another id.
void DevMapLook(const std::string& text) {
    std::istringstream words(text);
    std::string id, word;
    words >> id;
    if (id == "run" || id == kMapLookOff) {
        g_mapLook.test = id == "run" ? std::string() : std::string(kMapLookOff);
        g_mapLook.tuned.reset();
    } else if (const auto* base = MapLooks().Find(id)) {
        if (!g_mapLook.tuned || g_mapLook.tuned->id != id) g_mapLook.tuned = *base;
        g_mapLook.test = id;
        auto& l = *g_mapLook.tuned;
        while (words >> word) {
            const auto eq = word.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = word.substr(0, eq);
            double v[3] = {};
            const int n = std::sscanf(word.c_str() + eq + 1, "%lf,%lf,%lf", &v[0], &v[1], &v[2]);
            if (n < 1) continue;
            if (key == "light") l.light = std::clamp(v[0], 0.05, 4.0);
            else if (key == "least") l.least_light = std::clamp(v[0], 0.0, 10.0);
            else if (key == "saturation") l.saturation = std::clamp(v[0], 0.0, 2.0);
            else if (key == "start") l.fog_start = std::max(0.0, v[0]);
            else if (key == "end") l.fog_end = std::max(100.0, v[0]);
            else if (key == "most") l.fog_most = std::clamp(v[0], 0.0, 1.0);
            else if (key == "share") l.fog_share = std::clamp(v[0], 0.0, 10.0);
            else if (key == "floor") l.fog_least = std::clamp(v[0], 0.0, 10.0);
            else if (key == "dim" && std::isfinite(v[0])) {
                const int map = LookMapKey();
                std::erase_if(l.dim, [&](const auto& d) { return d.first == map; });
                l.dim.emplace_back(map, std::clamp(v[0], 0.1, 1.0));
            }
            else if (n == 3 && (key == "tint" || key == "color")) (key == "tint" ? l.tint : l.fog_color) = {v[0], v[1], v[2]};
            else RM_LOGW("dev look: no number '%s'", key.c_str());
        }
        RM_LOGW("dev look %s: light %.2f least %.2f saturation %.2f tint %.2f,%.2f,%.2f start %.0f end %.0f most %.2f color %.2f,%.2f,%.2f "
                "share %.2f floor %.2f dim %.2f (map %d)%s", id.c_str(), l.light, l.least_light, l.saturation, l.tint[0], l.tint[1], l.tint[2],
                l.fog_start, l.fog_end, l.fog_most, l.fog_color[0], l.fog_color[1], l.fog_color[2], l.fog_share, l.fog_least,
                l.DimOn(LookMapKey()), LookMapKey(), scenelook::Ready() ? "" : " (its hook is not there)");
    } else {
        RM_LOGW("dev look: no look '%s' (run, off or an id of economy.json map_looks)", id.c_str());
        return;
    }
    ++g_mapLook.serial;
}
