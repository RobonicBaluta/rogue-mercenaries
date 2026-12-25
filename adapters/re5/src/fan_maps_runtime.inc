// Fan-made maps from the mods folder (desk fan-made-maps-in-a-mods-maps-folder; the New Maps and Arenas workshop, 2026-12-15:
// "Each fan map is its own arena beside the stage it replaces"). Part of mod.cpp, before LoadContent. The player puts a map's
// download into RogueMercenaries\mods\Maps; nothing there is changed and the game folder is never written. When the game
// starts, each Mercenaries stage archive found there (s401.arc) is read for its floor and its maker's own enemy places
// (rm/fan_maps.h) and joins the content as an arena with a key of its own (40..91). The game reads the maker's file instead
// of its own while an arena plays there (UpdateModRedirects), and reads the stage again when two maps in a row share a
// stage's name (stage_files.h). Offline, normal runs only: the partner's PC has not the file, and a day's run and a style
// run are the same for everyone.

std::string Upper(std::string s);  // below, with the menus

std::wstring Widened(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

struct FanMap {
    rm::fanmaps::Entry entry;
    std::vector<fileredirect::Redirect> files;  // its stage's archive, and its "Sub" when it brings one
    std::string where;                          // under mods\Maps
    std::filesystem::path picture;              // the menus' picture of it: ours, or its floor plan ("": neither)
    std::string out;                            // why it does not play; "": it does
    bool needsPatch = false;                    // ... a game limited to 2 GB has no room for it
};
std::vector<FanMap> g_fanMaps;    // what mods\Maps held when the game started; read only after
bool g_fanFolderUsed = false;     // mods\Maps held something then

std::filesystem::path FanMapsFolder(const Paths& paths) { return paths.modDir / L"mods" / L"Maps"; }

// The fan map with this key on a run's map that plays here, or nullptr.
const FanMap* FanMapOf(int key) {
    // A hidden arena made over a fan map (rm::MapDef::fan_of: Nemesis' Raccoon City Cemetery, desk nemesis-as-a-boss) is that
    // fan map's: its files, its stage.
    if ((key < rm::fanmaps::kFirstKey || key > rm::fanmaps::kLastKey) && key >= 0 && g->content) {
        if (const rm::MapDef* hidden = g->content->FindMapByStage(key); hidden != nullptr && hidden->fan_of >= 0) key = hidden->fan_of;
    }
    if (key < rm::fanmaps::kFirstKey || key > rm::fanmaps::kLastKey) return nullptr;
    for (const FanMap& m : g_fanMaps) {
        if (m.entry.key == key && m.out.empty()) return &m;
    }
    return nullptr;
}

// Each map's key stays its own between sessions (fan_maps.json in the data folder), so a saved run and a map's picture mean
// the same map the next time.
std::map<std::string, int> ReadFanKeys(const std::filesystem::path& file) {
    std::map<std::string, int> keys;
    std::string text;
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return keys;
    if (!ReadText(file, text)) return keys;
    const nlohmann::json doc = nlohmann::json::parse(text, nullptr, false);
    if (!doc.is_object() || !doc.contains("keys") || !doc["keys"].is_object()) {
        RM_LOGW("fan maps: %s is not readable: the maps get their keys anew", rm::PathText(file.filename()).c_str());
        return keys;
    }
    std::set<int> used;
    for (const auto& [id, key] : doc["keys"].items()) {
        if (!key.is_number_integer()) continue;
        const int k = key.get<int>();
        if (k >= rm::fanmaps::kFirstKey && k <= rm::fanmaps::kLastKey && used.insert(k).second) keys[id] = k;
    }
    return keys;
}

void WriteFanKeys(const std::filesystem::path& file, const std::map<std::string, int>& keys) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::filesystem::path temp = std::filesystem::path(file.wstring() + L".part");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << nlohmann::json{{"schema_version", 1}, {"keys", keys}}.dump(2) << "\n";
        out.close();  // what a full disk could not take shows only now: the file there stays then
        if (!out) {
            RM_LOGW("fan maps: %s could not be written", rm::PathText(file.filename()).c_str());
            return;
        }
    }
    std::filesystem::rename(temp, file, ec);
    if (ec) RM_LOGW("fan maps: %s could not be written (%s)", rm::PathText(file.filename()).c_str(), ec.message().c_str());
}

// A fan map's picture for the menus (desk things-i-ve-noticed, 2026-12-16): the one that comes with the mod for a map it knows
// (configs\fan_maps\<id>.jpg), else its floor plan (floor_plan.h), drawn once from the map's own walk mesh and drawn again when
// the map's file is a newer one. Empty when it could not be kept: the menus show the picture taken from the game then.
std::filesystem::path FanMapPicture(const Paths& paths, const rm::fanmaps::Entry& e, const std::vector<rm::fanmaps::Face>& mesh,
                                    const std::filesystem::path& archive) {
    std::error_code ec;
    const std::filesystem::path ours = paths.configDir / L"fan_maps" / Widened(e.id + ".jpg");
    if (std::filesystem::is_regular_file(ours, ec)) return ours;
    if (paths.dataDir.empty()) return {};
    const std::filesystem::path folder = paths.dataDir / L"map_pictures", plan = folder / floorplan::FileName(e.key);
    if (std::filesystem::is_regular_file(plan, ec)) {
        std::error_code ofPlan, ofMap;
        const auto drawn = std::filesystem::last_write_time(plan, ofPlan), made = std::filesystem::last_write_time(archive, ofMap);
        if (!ofPlan && !ofMap && drawn >= made) return plan;
    }
    std::vector<rm::fanmaps::Point> used = e.arena.points;
    used.insert(used.end(), e.arena.chests.begin(), e.arena.chests.end());
    const std::vector<std::uint8_t> bytes = floorplan::Bitmap(floorplan::Draw(mesh, used));
    if (bytes.empty()) return {};
    std::filesystem::create_directories(folder, ec);
    const std::filesystem::path part = std::filesystem::path(plan.wstring() + L".part");
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            RM_LOGW("fan maps: the floor plan of %s could not be written", e.id.c_str());
            return {};
        }
    }
    std::filesystem::rename(part, plan, ec);
    if (ec) return {};
    RM_LOGI("fan maps: %s has no picture of ours: its floor plan drawn (%s)", e.id.c_str(), rm::PathText(plan.filename()).c_str());
    return plan;
}

// The mod managers' note of a download (modinfo.ini), beside the archive or in a folder above it, up to its own folder in
// mods\Maps.
rm::fanmaps::Info FanMapInfo(const std::filesystem::path& archive, const std::filesystem::path& root) {
    const std::string top = modfiles::LowerPath(root);
    for (std::filesystem::path folder = archive.parent_path(); !folder.empty(); folder = folder.parent_path()) {
        std::string text;
        std::error_code ec;
        const std::filesystem::path note = folder / L"modinfo.ini";
        if (std::filesystem::is_regular_file(note, ec) && std::filesystem::file_size(note, ec) < 256 * 1024 && ReadText(note, text))
            return rm::fanmaps::ReadInfo(text);
        if (modfiles::LowerPath(folder) == top || folder == folder.parent_path()) break;
    }
    return {};
}

// What mods\Maps holds. Only the parts of an archive that say where its floor is and what its maker placed are read (a few
// hundred KB of up to 600 MB).
// `names`: the maps' already taken.
std::vector<FanMap> ScanFanMaps(const Paths& paths, const rm::EconomyConfig::FanMaps& config, std::set<std::string> names) {
    std::vector<FanMap> out;
    const std::filesystem::path root = FanMapsFolder(paths);
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) return out;
    const fileredirect::PassThrough realFiles;
    std::vector<std::filesystem::path> archives;
    modfiles::WalkFiles(root, -1, [&](const std::filesystem::path& file, int) {
        // The package's own notes are no map; a download waiting to be unpacked is something of the player's.
        if (LowerAscii(rm::PathText(file.extension())) != ".txt") g_fanFolderUsed = true;
        if (rm::fanmaps::StageOfFile(rm::PathText(file.filename())) >= 0 && modfiles::IsArcFile(file)) archives.push_back(file);
    });
    if (archives.empty()) return out;
    const std::filesystem::path keysFile = paths.dataDir / L"fan_maps.json";
    std::map<std::string, int> keys = ReadFanKeys(keysFile);
    const std::map<std::string, int> keysBefore = keys;
    const bool patched = bingounits::LargeAddress();
    const auto scan = [&](const std::filesystem::path& file) {
        const int stage = rm::fanmaps::StageOfFile(rm::PathText(file.filename()));
        FanMap map;
        map.where = rm::PathText(modfiles::PlainPath(file).lexically_relative(modfiles::PlainPath(root)));
        rm::fanmaps::Entry& e = map.entry;
        e.stage = stage;
        rm::fanmaps::Named named = rm::fanmaps::NameOf(config, stage, map.where, FanMapInfo(file, root));
        e.id = std::move(named.id);
        e.name = std::move(named.name);
        e.maker = std::move(named.maker);
        e.cult = named.cult;
        // The same map twice (an older copy, a variant in another folder): the first that plays.
        const auto twin = std::find_if(out.begin(), out.end(), [&](const FanMap& m) { return m.entry.id == e.id; });
        if (twin != out.end() && (twin->out.empty() || twin->needsPatch)) {
            RM_LOGI("fan maps: %s left out: %s is the same map", map.where.c_str(), twin->where.c_str());
            return;
        }
        const std::string tail = "Image\\Archive\\s" + std::to_string(400 + stage);
        map.files.push_back({fileredirect::NormaliseTail(Widened(tail + ".arc")), file.wstring()});
        const std::filesystem::path sub = file.parent_path() / Widened("s" + std::to_string(400 + stage) + "Sub.arc");
        if (std::filesystem::is_regular_file(sub, ec) && modfiles::IsArcFile(sub))
            map.files.push_back({fileredirect::NormaliseTail(Widened(tail + "Sub.arc")), sub.wstring()});

        rm::fanmaps::File source;
        source.size = static_cast<std::uint64_t>(std::filesystem::file_size(file, ec));
        const auto stream = std::make_shared<std::ifstream>(file, std::ios::binary);
        source.read = [stream](std::uint64_t at, std::uint8_t* to, std::size_t bytes) {
            stream->clear();
            stream->seekg(static_cast<std::streamoff>(at));
            return static_cast<bool>(stream->read(reinterpret_cast<char*>(to), static_cast<std::streamsize>(bytes)));
        };
        std::string why;
        const auto found = rm::fanmaps::Read(source, stage, &why);
        if (!found) {
            map.out = why;
        } else if (auto arena = rm::fanmaps::Lay(*found, &why); !arena) {
            map.out = why;
        } else {
            e.arena = std::move(*arena);
            e.hourglasses = found->hourglasses;
            if (!patched && !rm::fanmaps::FitsPlainGame(config, found->weight)) {
                map.needsPatch = true;
                map.out = "the game has no room for it without the 4GB Patch";
            }
            e.key = rm::fanmaps::KeyOf(keys, e.id);
            if (e.key < 0) map.out = "no arena number is left";
            e.name = rm::fanmaps::ToldApart(e.name, stage, names);
            names.insert(e.name);
            if (e.key >= 0) map.picture = FanMapPicture(paths, e, found->mesh, file);
            RM_LOGI("fan maps: %s (%s%s) from %s: arena %d on stage %d, %zu spawn points (%d its maker's), %zu chests, %d hourglass(es); "
                    "%.0f MB file, %.0f MB textures, %.0f MB heap",
                    e.id.c_str(), e.name.c_str(), e.maker.empty() ? "" : (", by " + e.maker).c_str(), map.where.c_str(), e.key, 400 + stage,
                    e.arena.points.size(), e.arena.own, e.arena.chests.size(), e.hourglasses, found->weight.file_mb, found->weight.textures_mb,
                    found->weight.heap_mb);
        }
        if (!map.out.empty()) RM_LOGW("fan maps: %s (%s) does not play: %s", e.name.c_str(), map.where.c_str(), map.out.c_str());
        if (twin != out.end()) *twin = std::move(map);
        else out.push_back(std::move(map));
    };
    for (const std::filesystem::path& file : archives) {
        try {
            scan(file);
        } catch (const std::exception& e) {  // one file never takes the others with it
            RM_LOGW("fan maps: %s could not be read (%s)", rm::PathText(file.filename()).c_str(), e.what());
        }
    }
    if (keys != keysBefore) WriteFanKeys(keysFile, keys);
    return out;
}

// The content with the fan maps among its maps; one the content refuses is left out and said, the others stay.
void AddFanMaps(const Paths& paths, const rm::ContentSources& sources, rm::ContentLoadResult& loaded) {
    if (!loaded.ok() || !loaded.content->economy().fan_maps.enabled) return;
    const auto started = std::chrono::steady_clock::now();
    std::set<std::string> names;
    for (const rm::MapDef& m : loaded.content->maps()) names.insert(m.name);
    try {
        g_fanMaps = ScanFanMaps(paths, loaded.content->economy().fan_maps, std::move(names));
    } catch (const std::exception& e) {
        RM_LOGW("fan maps: mods\\Maps could not be read (%s): no fan map this session", e.what());
        g_fanMaps.clear();
        return;
    }
    const auto with = [&sources](const std::vector<rm::fanmaps::Entry>& entries) {
        rm::ContentSources s = sources;
        s.maps = rm::fanmaps::AddMaps(s.maps, entries);
        return rm::Content::LoadFromStrings(s);
    };
    std::vector<rm::fanmaps::Entry> entries;
    for (const FanMap& m : g_fanMaps) {
        if (m.out.empty()) entries.push_back(m.entry);
    }
    if (entries.empty()) return;
    rm::ContentLoadResult all = with(entries);
    if (!all.ok()) {
        entries.clear();
        for (FanMap& m : g_fanMaps) {
            if (!m.out.empty()) continue;
            const rm::ContentLoadResult alone = with({m.entry});
            if (alone.ok()) {
                entries.push_back(m.entry);
                continue;
            }
            m.out = alone.errors.empty() ? std::string("refused") : alone.errors.front();
            for (const std::string& e : alone.errors) RM_LOGW("fan maps: %s left out: %s", m.entry.id.c_str(), e.c_str());
        }
        all = with(entries);
    }
    if (!all.ok()) {
        for (FanMap& m : g_fanMaps) {
            if (m.out.empty()) m.out = "refused";
        }
        RM_LOGW("fan maps: none added: %s", all.errors.empty() ? "?" : all.errors.front().c_str());
        return;
    }
    loaded = std::move(all);
    for (const FanMap& m : g_fanMaps) {
        if (m.out.empty()) portraits::SetMapPicture(m.entry.key, m.picture, floorplan::Credit(Plain(m.entry.maker)));
    }
    RM_LOGI("fan maps: %zu play in offline runs (read in %lld ms)", entries.size(),
            static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()));
}

// Whether the next stage load is a run's of this PC's own (on, starting or armed), never an online match's.
bool FanMapLoadsOwned() {
    const bool onlineLoads = g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6;
    return !onlineLoads && (g->run->HasActiveRun() || g->rogueModePending || autopilot::Armed());
}

// The fan map the stage loads are for now: its arena's, in a run; the game's own files otherwise (its own Mercenaries, online).
const FanMap* FanMapForLoads() { return !g_fanMaps.empty() && FanMapLoadsOwned() ? FanMapOf(CurrentMapKey()) : nullptr; }

void FanMapArenaBegan() {
    const FanMap* map = FanMapOf(CurrentMapKey());
    if (map == nullptr || !g->run->HasActiveRun()) return;
    const rm::fanmaps::Entry& e = map->entry;
    RM_LOGI("fan maps: the arena is on %s (stage %d, %s)", e.id.c_str(), 400 + e.stage, map->where.c_str());
    const std::string by = e.maker.empty() ? std::string("A FAN-MADE MAP") : "MAP BY " + Upper(Plain(e.maker));
    g->noticeNext = g->noticeNext.empty() ? by : by + "   " + g->noticeNext;
}

// The fan maps a run fought on, with their makers, for its end (as the mod enemies').
std::string FanMapCredits(const rm::RunSummary& s) {
    std::string out;
    for (const FanMap& m : g_fanMaps) {
        const rm::fanmaps::Entry& e = m.entry;
        const bool met = s.final_arena == e.name ||
                         std::any_of(s.arenas.begin(), s.arenas.end(), [&](const rm::ArenaResult& a) { return a.stop_id.empty() && a.arena_name == e.name; });
        if (met && m.out.empty()) out += (out.empty() ? "" : "\n") + Plain(e.name) + (e.maker.empty() ? std::string() : " (by " + Plain(e.maker) + ")");
    }
    return out;
}

// ---- MOD SETTINGS' FAN MAPS line: shown once mods\Maps holds anything; it only tells ----
// This session's downloads in mods\Maps.
struct FanMapUnpacks {
    bool going = false, done = false;
    std::string failed;  // the first that could not be unpacked, and why
};
FanMapUnpacks FanMapsUnpacking() {
    FanMapUnpacks out;
    const std::filesystem::path root = FanMapsFolder(g->paths);
    std::lock_guard lock(g_unpackMutex);
    for (const Unpack& u : g_unpacks) {
        if (!modfiles::IsBelowFolder(u.archive, root)) continue;
        out.going = out.going || !u.done;
        out.done = out.done || (u.done && u.ok);
        if (u.done && !u.ok && out.failed.empty())
            out.failed = Plain(rm::PathText(u.archive.filename()).substr(0, 40)) + ":\n" +
                         (u.kind == modunpack::Kind::Unknown ? "not a ZIP, RAR or 7z file" : u.why.empty() ? "no reason given" : Plain(u.why.substr(0, 60)));
    }
    return out;
}
bool FanMapsRowShown() {
    if (!g->content->economy().fan_maps.enabled) return false;
    if (g_fanFolderUsed) return true;
    const FanMapUnpacks now = FanMapsUnpacking();
    return now.going || now.done || !now.failed.empty();
}
std::string FanMapsRowText() {
    const auto playing = std::count_if(g_fanMaps.begin(), g_fanMaps.end(), [](const FanMap& m) { return m.out.empty(); });
    const auto patch = std::count_if(g_fanMaps.begin(), g_fanMaps.end(), [](const FanMap& m) { return m.needsPatch; });
    const FanMapUnpacks now = FanMapsUnpacking();
    if (now.going) return "FAN MAPS   UNPACKING";
    if (now.done) return "FAN MAPS   RESTART THE GAME";
    if (!now.failed.empty()) return "FAN MAPS   NOT UNPACKED";
    if (playing > 0) return "FAN MAPS   " + std::to_string(playing) + " FOUND";
    return patch > 0 ? "FAN MAPS   NEED THE 4GB PATCH" : "FAN MAPS   NONE FOUND";
}
std::string FanMapsRowHelp() {
    const FanMapUnpacks now = FanMapsUnpacking();
    if (now.going) return "A map's download is being unpacked.";
    if (now.done) return "A map was just unpacked: close the game and start\nit again, and runs can have it.";
    if (!now.failed.empty()) return now.failed + ".\nUnpack it there yourself, then restart the game.";
    std::string names, patch, refused;
    for (const FanMap& m : g_fanMaps) {
        std::string& to = m.out.empty() ? names : m.needsPatch ? patch : refused;
        to += (to.empty() ? "" : ", ") + Plain(m.entry.name);
    }
    if (g_fanMaps.empty()) return "No map found in mods\\Maps: put a map's download\ninto its folder there (HOW TO ADD MODS.txt).";
    std::string help = names.empty() ? std::string() : names + ".\nArenas of offline runs, beside the game's own.";
    if (!patch.empty()) help += (help.empty() ? "" : "\n") + std::string("Only with the 4GB Patch: ") + patch + ".";
    if (!refused.empty()) help += (help.empty() ? "" : "\n") + std::string("Not playable: ") + refused + " (why: the log).";
    return help;
}
