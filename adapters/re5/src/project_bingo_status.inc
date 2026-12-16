// Project Bingo (RE4 Enemies) in MOD SETTINGS, and what of it the run may plan (desk project-bingo-re4-enemies, answered
// 2026-12-15, install "one"). Part of mod.cpp, after EmStatus. bingo_plugin.h starts it, bingo_units.h makes its enemies.

bool IsBingoDownload(const std::filesystem::path& archive) {
    return modfiles::IsBelowFolder(archive, BingoDropFolder()) || pluginmods::HasText(archive.filename().wstring(), L"project bingo");
}

pluginmods::Status BingoStatus() {
    static pluginmods::Status last;
    static double at = -100.0, firstAt = -1.0;
    const double now = Now();
    if (now - at < 2.0) return last;
    at = now;
    if (firstAt < 0.0) firstAt = now;
    if (!g->content || !g->content->economy().project_bingo.enabled) return last = {};
    const fileredirect::PassThrough realFiles;
    const bingoplugin::State& state = bingoplugin::Now();
    bingoplugin::Facts f;
    f.running = state.module != nullptr;
    f.supported = bingounits::Supported() || now - firstAt < 20.0;  // its own start-up puts its lookup in place
    f.giantSupported = bingounits::GiantSupported();
    f.foundAtStart = state.found;
    f.foundNow = !bingoplugin::Find(g->paths.gameDir.wstring()).empty();
    f.tooLong = state.tooLong;
    f.startError = state.error;
    f.archivesMissing = f.running && !bingoplugin::MissingArchives(state.root, {}).empty();
    f.lowMemory = bingounits::WentWithout();
    f.largeAddress = bingounits::LargeAddress();
    f.complaint = bingoplugin::Complaint();
    if (!f.foundNow) {
        // The MT Framework Extender's download alone (its page asks for it; this mod loads Project Bingo itself).
        modfiles::WalkFiles(BingoDropFolder(), 3, [&](const std::filesystem::path& file, int) {
            if (pluginmods::SameText(file.filename().wstring(), L"dinput8.dll")) f.loaderOnly = true;
        });
        std::lock_guard lock(g_unpackMutex);
        for (const Unpack& u : g_unpacks) {
            if (!IsBingoDownload(u.archive)) continue;
            if (!u.done) {
                f.unpacking = true;
            } else if (!u.ok && f.unpackProblem.empty()) {
                std::string why = u.kind == modunpack::Kind::Unknown ? "not a ZIP, RAR or 7z file" : (u.why.empty() ? "no reason given" : u.why);
                if (why.size() > 44) why = why.substr(0, 41) + "...";
                f.unpackProblem = why;
            }
        }
    }
    const pluginmods::Status s = bingoplugin::Judge(f);
    if (s.value != last.value) {
        std::string help = s.help;
        std::replace(help.begin(), help.end(), '\n', ' ');
        if (s.show) RM_LOGI("project bingo: %s (%s)%s", s.value.c_str(), help.c_str(),
                            state.observer ? "; its exception observer does not hear this mod's own reads" : "");
    }
    return last = s;
}

// The parts a run may plan: told to the run while none is on (a run keeps what it was planned with), from the moment the
// mod's own start-up has finished.
void TellRunAboutBingo(double now) {
    static double at = -100.0;
    if (g->run->HasActiveRun() || now - at < 1.0) return;
    at = now;
    rm::StringSet parts;
    for (const std::string_view part : {rm::bingo::kCult, rm::bingo::kSisters, rm::bingo::kGiant}) {
        if (bingounits::Possible(part)) parts.insert(std::string(part));
    }
    static rm::StringSet told;
    if (parts != told) {
        told = parts;
        std::string line;
        for (const std::string& p : parts) line += " " + p;
        RM_LOGI("project bingo: runs may have%s", line.empty() ? " none of it" : line.c_str());
    }
    g->run->SetProjectBingo(std::move(parts));
}
