// Fan-made maps from the mods folder (desk fan-made-maps-in-a-mods-maps-folder; the New Maps and Arenas workshop, 2026-12-15:
// "Each fan map is its own arena beside the stage it replaces"). Part of mod.cpp, before LoadContent. The player puts a map's
// download into RogueMercenaries\mods\Maps; nothing there is changed and the game folder is never written. When the game
// starts, each Mercenaries stage archive found there (s401.arc) is read for its floor and its maker's own enemy places
// (rm/fan_maps.h) and joins the content as an arena with a key of its own (40..91). The game reads the maker's file instead
// of its own while an arena plays there (UpdateModRedirects), and reads the stage again when two maps in a row share a
// stage's name (stage_files.h). Normal runs only: a day's run and a style run are the same for everyone. Online since 2026-12-28
// (the "Online: the next batch" workshop's M, "The ones both PCs have"): the maps both PCs have, by the lobby's words (below).

std::string Upper(std::string s);  // below, with the menus

std::wstring Widened(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

struct FanMap {
    rm::fanmaps::Entry entry;
    std::vector<fileredirect::Redirect> files;  // its stage's archive, and its "Sub" when it brings one
    std::string where;                          // under mods\Maps
    std::filesystem::path picture;              // the menus' picture of it: ours, or its floor plan ("": neither)
    std::string out;                            // why it does not play; "": it does
    bool needsPatch = false;                    // ... a game limited to 2 GB has no room for it
    std::uint64_t bytes = 0, subBytes = 0;      // its archive's size and its Sub's (0: none), its identity online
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
        if (std::filesystem::is_regular_file(sub, ec) && modfiles::IsArcFile(sub)) {
            map.files.push_back({fileredirect::NormaliseTail(Widened(tail + "Sub.arc")), sub.wstring()});
            const auto subSize = std::filesystem::file_size(sub, ec);
            map.subBytes = ec ? 0 : static_cast<std::uint64_t>(subSize);
        }

        rm::fanmaps::File source;
        source.size = static_cast<std::uint64_t>(std::filesystem::file_size(file, ec));
        map.bytes = ec ? 0 : source.size;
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
    RM_LOGI("fan maps: %zu play in runs, online the ones both PCs have (read in %lld ms)", entries.size(),
            static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()));
}

// Whether the next stage load is a run's of this PC's own (on, starting or armed), never an online match's.
bool FanMapLoadsOwned() {
    const bool onlineLoads = g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6;
    return !onlineLoads && (g->run->HasActiveRun() || g->rogueModePending || autopilot::Armed());
}

// ---- Fan maps online (2026-12-28, desk next-things-for-online, the "Online: the next batch" workshop's M) ----
// The user's pick, "The ones both PCs have": the lobby swaps a list of each PC's fan maps (name and size) and the host's routes
// take the ones both have, quietly (no lobby line, no prompt). online_fan_maps.h has the words, online_maps.h the session's list.

// A fan map's identity online (online_fan_maps.h): "" for one that does not play here (as RotationMaps: without the loader's
// hook a stage would keep the other map's file, stage_files.h).
std::string OnlineFanIdentity(const FanMap& m) {
    if (!m.out.empty() || !g->content || !resources::Available()) return {};
    const rm::MapDef* map = g->content->FindMapByStage(m.entry.key);
    if (map == nullptr || !map->rotation) return {};
    return rmre5::online_fans::Identity(m.entry.id, m.entry.stage, m.bytes, m.subBytes);
}

struct OnlineFanState {
    std::string word, digest;     // this PC's lobby word and its digest of the shared list
    std::size_t mine = 0, partner = 0, shared = 0;
    bool partnerRead = false;
    // Both PCs agreed (their digests equal) with this partner (Steam id) on the partner's word: kept so until the online menus are
    // left, another partner comes or this one's word changes (a second read, 2026-12-28: a member read that fails mid-run reads
    // as no fan maps, and the session's list and the host's pool went with it).
    bool held = false;
    std::uint64_t heldWith = 0;
    std::string heldWord;
};
OnlineFanState g_onlineFans;

// The session's list from the shared identities: each shared fan map with its key here, and each hidden map made over one
// (rm::MapDef::fan_of: Nemesis' Raccoon City Cemetery) after it, all in one order on both PCs (the content's hidden maps are in
// the handshake's hash).
std::vector<online_maps::FanSlot> OnlineFanSlots(const std::vector<std::string>& shared) {
    std::vector<std::pair<std::string, online_maps::FanSlot>> named;
    for (const FanMap& m : g_fanMaps) {
        const std::string id = OnlineFanIdentity(m);
        if (id.empty() || !std::binary_search(shared.begin(), shared.end(), id)) continue;
        named.push_back({id, {m.entry.key, m.entry.stage, m.entry.name}});
        for (const rm::MapDef& hidden : g->content->hidden_maps()) {
            if (hidden.fan_of == m.entry.key) named.push_back({id + "@" + std::to_string(hidden.stage), {hidden.stage, m.entry.stage, hidden.name}});
        }
    }
    std::sort(named.begin(), named.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<online_maps::FanSlot> out;
    for (auto& [id, slot] : named) {
        if (out.size() == online_maps::kMaxFan) break;
        out.push_back(std::move(slot));
    }
    return out;
}

// Twice a second with the online wear (DriveOnlineWear): this PC's word and digest for the lobby, the session's list once the
// partner's word is read, held once both PCs agree (OnlineFanState::held), none once the online menus are left.
void DriveOnlineFanMaps(bool active) {
    OnlineFanState& s = g_onlineFans;
    if (!active) {
        if (!online_maps::FanSession().empty()) RM_LOGI("online fan maps: the online menus are left: no shared fan map");
        online_maps::SetFanSession({});
        s = {};
        return;
    }
    const std::uint64_t person = online_sessions::PartnerPerson();  // the last partner's Steam id, kept once they leave
    std::vector<std::string> identities;
    if (g->content && g->content->economy().fan_maps.enabled) {
        for (const FanMap& m : g_fanMaps)
            if (std::string id = OnlineFanIdentity(m); !id.empty()) identities.push_back(std::move(id));
    }
    const std::string word = rmre5::online_fans::Encode(std::move(identities));
    const std::vector<std::string> mine = rmre5::online_fans::Decode(word).value_or(std::vector<std::string>{});
    const std::optional<std::string> partnerWord = online_sessions::PartnerFanMaps();
    const auto theirs = partnerWord ? rmre5::online_fans::Decode(*partnerWord) : std::nullopt;
    // Held: a read that fails, is gone or comes back empty changes nothing; another partner or a new word of theirs lets go.
    if (s.held) {
        const bool other = person != 0 && person != s.heldWith;
        const bool changed = theirs && !theirs->empty() && *partnerWord != s.heldWord;
        if (!other && !changed && word == s.word) {
            online_sessions::SetLocalFanMaps(s.word, s.digest);
            return;
        }
        RM_LOGI("online fan maps: the agreed list is let go (%s)", other ? "another partner" : changed ? "the partner's list changed" : "this PC's list changed");
        s.held = false;
        if (other) online_maps::SetFanSession({});  // none of the last partner's numbers stay for the next one's
    }
    const std::vector<std::string> shared = theirs ? rmre5::online_fans::Shared(mine, *theirs) : std::vector<std::string>{};
    const std::string digest = rmre5::online_fans::Digest(shared);
    online_sessions::SetLocalFanMaps(word, digest);
    if (partnerWord) {
        std::vector<online_maps::FanSlot> slots = OnlineFanSlots(shared);
        if (slots != online_maps::FanSession()) {
            std::string names;
            for (const auto& slot : slots) names += (names.empty() ? "" : ", ") + slot.name + " (" + std::to_string(slot.key) + ")";
            if (!online_maps::SetFanSession(slots)) RM_LOGW("online fan maps: the shared list could not be kept: none this session");
            else RM_LOGI("online fan maps: the session's shared fan maps: %s", names.empty() ? "none" : names.c_str());
        }
    }
    if (word != s.word || digest != s.digest || mine.size() != s.mine || shared.size() != s.shared || partnerWord.has_value() != s.partnerRead ||
        (theirs ? theirs->size() : 0) != s.partner) {
        RM_LOGI("online fan maps: this PC has %zu, the partner %s, both %zu%s", mine.size(),
                !partnerWord ? "not read yet" : !theirs ? "not readable" : std::to_string(theirs->size()).c_str(), shared.size(),
                digest.empty() ? "" : (" (digest " + digest + ")").c_str());
    }
    s.word = word;
    s.digest = digest;
    s.mine = mine.size();
    s.partner = theirs ? theirs->size() : 0;
    s.shared = shared.size();
    s.partnerRead = partnerWord.has_value();
    if (partnerWord && theirs && person != 0 && !online_maps::FanSession().empty() &&
        rmre5::online_fans::Agreed(digest, online_sessions::PartnerFanMapsBoth())) {
        s.held = true;
        s.heldWith = person;
        s.heldWord = *partnerWord;
        RM_LOGI("online fan maps: both PCs agree on %zu shared fan map(s) (digest %s): kept with this partner", shared.size(), digest.c_str());
    }
}

// Whether the host's routes may take the shared fan maps: the guest's digest of them is this PC's (both read the same words),
// held so once seen (OnlineFanState::held).
bool OnlineFanMapsAgreed() {
    return g_onlineFans.held && !online_maps::FanSession().empty();
}

// The shared fan maps the host's routes may take (its session's map pool, beside OnlineRoutePool): none until both PCs agree.
// A hidden map over one (Nemesis' cemetery) is a boss's arena: OnlineBossStages.
std::vector<int> OnlineFanPool() {
    if (netprobe::GroupSize() > 2) return {};
    std::vector<int> out;
    if (!g->content || !OnlineFanMapsAgreed()) return out;
    for (const online_maps::FanSlot& slot : online_maps::FanSession()) {
        const rm::MapDef* map = g->content->FindMapByStage(slot.key);
        if (map != nullptr && map->fan && !map->boss) out.push_back(slot.key);
    }
    return out;
}

// Nemesis' Raccoon City Cemetery online (2026-12-28, the workshop's M): his hidden arena made over that fan map, a boss arena
// of the session when both PCs have the fan map (the session lists it after it). Either PC's check of an arena's key.
bool OnlineNemesisFanKey(int stage) {
    if (!g->content || stage < 0) return false;
    const auto& nem = g->content->economy().nemesis;
    return nem.enabled && nem.fan_key >= 0 && stage == nem.fan_key && online_maps::IsFan(stage);
}
// ... and the host's: among its run's boss arenas, once both PCs agree on their shared fan maps.
bool OnlineNemesisFanShared() {
    if (netprobe::GroupSize() > 2) return false;
    return g->content && OnlineNemesisFanKey(g->content->economy().nemesis.fan_key) && OnlineFanMapsAgreed();
}

// The shared fan map this PC's online session travels to or plays now (-1: none): the trip's destination once its replay is
// armed, else the loaded online stage in a match.
int OnlineFanArena() {
    int stage = autopilot::OnlineRematchStage();
    if (stage < 0 && g->match.inMatch) stage = host::OnlineStageKey();
    return online_maps::IsFan(stage) ? stage : -1;
}

// The fan map the stage loads are for now: its arena's, in a run; online, a shared fan map's the session goes to or plays;
// the game's own files otherwise (its own Mercenaries).
const FanMap* FanMapForLoads() {
    if (g_fanMaps.empty()) return nullptr;
    if (FanMapLoadsOwned()) return FanMapOf(CurrentMapKey());
    if (!(g->onlineMenuMode >= 1 && g->onlineMenuMode <= 6)) return nullptr;
    const int key = OnlineFanArena();
    const FanMap* map = key >= 0 ? FanMapOf(key) : nullptr;
    static int told = -2;
    if (key != told) {
        told = key;
        if (map != nullptr)
            RM_LOGI("online fan maps: the session's arena %d is %s: its stage %d's loads read %s", key, map->entry.id.c_str(), 400 + map->entry.stage,
                    map->where.c_str());
    }
    return map;
}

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
    std::string help = names.empty() ? std::string() : names + ".\nArenas beside the game's own; online, the ones both\nPCs have.";
    if (!patch.empty()) help += (help.empty() ? "" : "\n") + std::string("Only with the 4GB Patch: ") + patch + ".";
    if (!refused.empty()) help += (help.empty() ? "" : "\n") + std::string("Not playable: ") + refused + " (why: the log).";
    return help;
}
