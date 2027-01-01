// Rogue Launcher without its window (RogueLauncher.exe --cli ...): the end-to-end test drives it against a local server, and
// it is there for anyone who wants a script.
//
//   --server URL   --game DIR   --data DIR (the launcher's own folder; default %LOCALAPPDATA%\RogueLauncher)
//   --token T (a sign-in's token, not kept)   --ignore-running (a test's own folder while the game runs)
//   status                         the installed version, switches, the server's lists
//   install VERSION [--unlocked] [--plugin] [--fanmaps]
//   check                          what differs from the installed version's files
//   putback                        the last install's backup put back
//   pack ID | unpack ID            a weapon pack in or out
//   copies                         the progress copies
//   launcher                       whether the server's launcher is signed (what the window checks before updating itself)
//   mods                           the MODS tabs' downloads (costumes, enemies, Enhanced Movement): each one's state
//   take ID FILE                   FILE (a download) unpacked, checked and moved into ID's folder, as GET's catch does
//   drop ID                        ID's folder emptied (REMOVE)
//   newer                          the Nexus pages with a newer file than the list's (asks Nexus)
//   nexus-key [KEY] | nexus-forget  a personal Nexus API key checked and kept (the test build for Nexus), or who it is; forgotten
//   fetch ID                       ID's file straight from Nexus with that key (Premium; exit 5 when Nexus says no), then as take

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "engine.h"
#include "version.h"

namespace rl {

namespace {

void Out(const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

std::string SwitchText(const rm::launcher::Switches& s) {
    return std::string(s.unlocked ? "unlocked" : "normal") + (s.plugin ? ", plugin" : ", dinput8.dll") + (s.fanMaps ? ", fan maps" : "");
}

}  // namespace

int RunCli(const std::vector<std::wstring>& args) {
    std::wstring data, game, server, token;
    bool ignoreRunning = false;
    std::vector<std::string> rest;
    rm::launcher::Switches sw;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        auto next = [&]() { return i + 1 < args.size() ? args[++i] : std::wstring(); };
        if (a == L"--cli") continue;
        if (a == L"--data") data = next();
        else if (a == L"--game") game = next();
        else if (a == L"--server") server = next();
        else if (a == L"--token") token = next();
        else if (a == L"--ignore-running") ignoreRunning = true;
        else if (a == L"--unlocked") sw.unlocked = true;
        else if (a == L"--plugin") sw.plugin = true;
        else if (a == L"--fanmaps") sw.fanMaps = true;
        else rest.push_back(Utf8(a));
    }
    Engine e(data);
    e.LoadSettings();
    e.LoadAccount();
    if (!game.empty()) e.settings.game = game;
    if (!server.empty()) e.settings.server = Utf8(server);
    if (!token.empty()) e.token = Utf8(token);
    e.checkRunning = !ignoreRunning;
    if (e.settings.game.empty()) {
        const auto games = e.FindGames();
        if (!games.empty()) e.settings.game = games.front();
    }
    const std::string cmd = rest.empty() ? "status" : rest[0];
    const std::string arg = rest.size() > 1 ? rest[1] : "";
    Progress quiet;
    double lastShown = -1;
    Progress loud;
    loud.report = [&](const std::string& step, double f, const std::string&) {
        if (f - lastShown >= 0.25 || f >= 1.0) {
            Out("  " + step + " " + std::to_string(static_cast<int>(f * 100)) + "%");
            lastShown = f;
        }
    };

    // A personal Nexus API key (the test build Nexus asks to see before it gives the launcher a sign-in).
    if (cmd == "nexus-forget") {
        e.ForgetNexusKey();
        Out("forgotten");
        return 0;
    }
    if (cmd == "nexus-key") {
        rm::moddl::NexusAccount who;
        if (!arg.empty()) {
            const Result r = e.SetNexusKey(arg, who);
            Out(r.message);
            return r.ok ? 0 : 1;
        }
        const std::string key = e.NexusKey();
        if (key.empty()) { Out("no key"); return 1; }
        std::string error;
        who = e.NexusCheck(key, error);
        Out(who.ok ? who.name + (who.premium ? " (Premium)" : " (free)") : error);
        return who.ok ? 0 : 1;
    }

    // The mods folder's downloads: no server (their files come from their makers' pages).
    if (cmd == "mods" || cmd == "take" || cmd == "drop" || cmd == "newer" || cmd == "fetch") {
        const rm::moddl::List l = e.ReadMods();
        if (!l.error.empty()) { Out(l.error); return 1; }
        if (cmd == "mods") {
            const auto states = e.ScanMods(l);
            for (std::size_t i = 0; i < l.items.size(); ++i) {
                const auto& d = l.items[i];
                const auto& s = states[i];
                const char* word = s.missingEm ? "needs Enhanced Movement" : s.state == 2 ? (s.inFolder ? "ready" : "ready elsewhere") :
                                   s.state == 1 ? "downloaded" : "missing";
                Out(d.Id() + "  " + word + (s.where.empty() ? "" : " (" + s.where + ")") + "  " + rm::moddl::SizeText(d.Bytes()) + "  " + d.get);
            }
            for (const auto& f : e.DownloadFolders()) Out("watching " + Utf8(f));
            return 0;
        }
        if (cmd == "newer") {
            for (const int m : e.NexusNewer(l)) Out("a newer file on mods/" + std::to_string(m));
            return 0;
        }
        const int i = l.Find(arg);
        if (i < 0) { Out("no such download: " + arg); return 1; }
        const auto& d = l.items[static_cast<std::size_t>(i)];
        if (cmd == "drop") {
            const Result r = e.RemoveMod(d);
            Out(r.message);
            return r.ok ? 0 : 1;
        }
        if (cmd == "fetch") {
            std::wstring file;
            bool notPremium = false;
            const Result f = e.FetchMod(l, d, loud, file, &notPremium);
            if (!f.ok) { Out(f.message); return notPremium ? 5 : 1; }
            bool notThis = false;
            const Result r = e.TakeMod(d, file, loud, &notThis);
            e.ForgetFetch(file);
            Out(r.message);
            return r.ok ? 0 : notThis ? 4 : 1;
        }
        if (rest.size() < 3) { Out("which file?"); return 1; }
        bool notThis = false;
        const Result r = e.TakeMod(d, Wide(rest[2]), loud, &notThis);
        Out(r.message);
        return r.ok ? 0 : notThis ? 4 : 1;
    }

    Catalogue cat = e.FetchCatalogue();
    Installed inst = e.ReadInstalled(&cat);
    if (cmd == "status") {
        Out("launcher " RL_VERSION ", server " + e.Server() + (cat.loaded ? "" : " (offline: " + cat.error + ")"));
        Out("game " + Utf8(e.settings.game) + (Engine::IsGameDir(e.settings.game) ? "" : " (no re5dx9.exe there)"));
        Out("installed " + (inst.any ? (inst.version.empty() ? std::string("an unknown version") : inst.version) + " (" + SwitchText(inst.sw) + ")" +
                                           (inst.byHand ? ", by hand" : "") + (inst.foreignDinput ? ", another mod's dinput8.dll" : "")
                                     : std::string("nothing")));
        std::string pub, tester;
        for (const auto& v : cat.pub) pub += v.version + " ";
        for (const auto& v : cat.tester) tester += v.version + " ";
        Out("public " + pub);
        Out("tester " + tester + (cat.testerCount && cat.tester.empty() ? "(" + std::to_string(cat.testerCount) + " for Beta Testers)" : ""));
        Out("signed in " + (cat.signedIn ? cat.you + (cat.isTester ? " (Beta Tester)" : "") : std::string("no")));
        return cat.loaded ? 0 : 2;
    }
    if (cmd == "install" || cmd == "check") {
        const std::string v = cmd == "check" ? inst.version : arg;
        if (cmd == "check") sw = inst.sw;
        if (v.empty()) { Out("which version?"); return 1; }
        std::string error;
        const auto m = e.FetchManifest(v, error);
        if (!m) { Out("no manifest: " + error); return 1; }
        if (cmd == "check") {
            const PlanInfo pi = e.MakePlan(*m, sw, inst);
            if (!pi.ok) { Out(pi.error); return 1; }
            const auto n = pi.plan.fetch.size() + pi.plan.copy.size() + pi.plan.remove.size();
            Out(n ? std::to_string(n) + " file(s) differ from " + v + "'s" : "all " + std::to_string(pi.files) + " files are " + v + "'s");
            for (const auto& f : pi.plan.fetch) Out("  differs " + f.path);
            for (const auto& f : pi.plan.copy) Out("  differs " + f.path);
            for (const auto& r : pi.plan.remove) Out("  extra   " + r);
            return n ? 3 : 0;
        }
        const PlanInfo pi = e.MakePlan(*m, sw, inst);
        if (pi.ok) Out("plan: " + std::to_string(pi.plan.fetch.size()) + " to download (" + Megabytes(pi.plan.fetchBytes) + "), " +
                       std::to_string(pi.plan.copy.size()) + " from the cache, " + std::to_string(pi.plan.same.size()) + " as they are, " +
                       std::to_string(pi.plan.remove.size()) + " to remove");
        const Result r = e.Install(*m, sw, inst, loud);
        Out(r.message);
        if (r.ok) e.CheckIn(e.ReadInstalled(&cat));
        return r.ok ? 0 : 1;
    }
    if (cmd == "putback") {
        const auto list = e.Backups();
        if (list.empty()) { Out("no backups"); return 1; }
        const Result r = e.PutBack(list.front(), quiet);
        Out(r.message);
        return r.ok ? 0 : 1;
    }
    if (cmd == "pack" || cmd == "unpack") {
        for (const auto& p : cat.packs) {
            if (p.id != arg) continue;
            const Result r = cmd == "pack" ? e.InstallPack(p, loud) : e.RemovePack(p);
            Out(r.message);
            return r.ok ? 0 : 1;
        }
        Out("no such pack");
        return 1;
    }
    if (cmd == "launcher") {  // what the window would do with the server's launcher (the tests: without replacing this exe)
        if (cat.launcherVersion.empty()) { Out("the server names no launcher"); return 1; }
        const bool sig = Engine::LauncherIsSigned(cat);
        Out("launcher " + cat.launcherVersion + (sig ? " signed" : " not signed") + (rm::launcher::IsNewer(cat.launcherVersion, RL_VERSION) ? ", newer" : ""));
        return sig ? 0 : 3;
    }
    if (cmd == "copies") {
        for (const auto& c : e.ProgressCopies()) Out(c.at + "  " + c.why + "  (" + std::to_string(c.files) + " files)");
        return 0;
    }
    Out("unknown command: " + cmd);
    return 1;
}

}  // namespace rl
