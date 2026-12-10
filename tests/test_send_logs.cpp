// Test builds' logs (the user's picks in the Online: What's Next workshop, 2026-12-09, T2 "upload" and T3 "auto"): the
// Windows user name out of the files, the 10 MB cap, the meta each upload carries, the service's answers, the outbox, a
// crash read from the previous start's log and an online session watched from its first match to the menus
// (adapters/re5/src/send_logs.h). Nothing here touches the network.
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../adapters/re5/src/send_logs.h"

using namespace rmre5::sendlogs;

namespace {

const Part* FindPart(const std::vector<Part>& parts, const std::string& name) {
    for (const Part& p : parts) {
        if (p.name == name) return &p;
    }
    return nullptr;
}

std::string Lines(std::size_t count, std::size_t width, char fill) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) out += std::string(width - 1, fill) + "\n";
    return out;
}

}  // namespace

// ---- the user name ----------------------------------------------------------------------------------------------------------

TEST_CASE("The Windows user name in paths becomes USER", "[send-logs]") {
    CHECK(UserFromProfile("C:\\Users\\rober") == "rober");
    CHECK(UserFromProfile("C:\\users\\steamuser\\") == "steamuser");  // Proton's
    CHECK(UserFromProfile("rober").empty());

    // Either slash, any case, JSON's doubled backslashes.
    CHECK(Scrub("log at C:\\Users\\rober\\AppData\\Local\\RogueMercenaries\\logs", "rober") ==
          "log at C:\\Users\\USER\\AppData\\Local\\RogueMercenaries\\logs");
    CHECK(Scrub("\"C:\\\\Users\\\\Rober\\\\AppData\"", "rober") == "\"C:\\\\Users\\\\USER\\\\AppData\"");
    CHECK(Scrub("c:/users/rober/Desktop", "rober") == "c:/users/USER/Desktop");
    // The bare name as a folder of its own anywhere in a path.
    CHECK(Scrub("G:\\rober\\games\\re5", "rober") == "G:\\USER\\games\\re5");
    CHECK(Scrub("Z:/home/rober/x", "rober") == "Z:/home/USER/x");
    // Not inside other words, nor a longer folder name that starts with it.
    CHECK(Scrub("robert said rober", "rober") == "robert said rober");
    CHECK(Scrub("C:\\Users\\rober.old\\x", "rober") == "C:\\Users\\rober.old\\x");
    CHECK(Scrub("C:\\Users\\roberta\\x", "rober") == "C:\\Users\\roberta\\x");
    // A short name only right after Users (elsewhere it would hit too much).
    CHECK(Scrub("C:\\Users\\al\\AppData and D:\\al\\x", "al") == "C:\\Users\\USER\\AppData and D:\\al\\x");
    // Nothing to take out: the text as it was.
    CHECK(Scrub("C:\\Users\\rober\\x", "") == "C:\\Users\\rober\\x");
    CHECK(Scrub("C:\\Users\\user\\x", "user") == "C:\\Users\\user\\x");
    // The name at the path's end, before a quote or a line's end.
    CHECK(Scrub("dir=C:\\Users\\rober\n", "rober") == "dir=C:\\Users\\USER\n");
    CHECK(Scrub("\"C:/Users/rober\"", "rober") == "\"C:/Users/USER\"");
}

TEST_CASE("The leaderboards' secret is never sent", "[send-logs]") {
    CHECK(Forbidden("leaderboard.json"));
    CHECK(Forbidden("Leaderboard.JSON"));
    CHECK_FALSE(Forbidden("leaderboard.broken.json"));
    CHECK_FALSE(Forbidden("menu_settings.json"));
}

// ---- a crash dump (the Next Improvements workshop, 2026-12-10, T1: "the crash reader first") --------------------------------

namespace {
std::string Utf16(const std::string& text) {
    std::string out;
    for (char c : text) {
        out.push_back(c);
        out.push_back('\0');
    }
    return out;
}
}  // namespace

TEST_CASE("A crash dump's names are overwritten in place, as text and as UTF-16", "[send-logs]") {
    const std::string secret = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    std::string dump = std::string("MDMP\x93\xA7\0\0", 8) + Utf16("C:\\Users\\Rober\\AppData\\Local\\RogueMercenaries\\x.dll") +
                       std::string("\x01\x02", 2) + "G:\\rober\\games" + std::string(3, '\0') + "key=" + secret + ";" +
                       Utf16("0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF") + "robert C:\\Users\\roberta\\y";
    const std::size_t size = dump.size();
    const int hits = ScrubBytes(dump, {"rober"}, {secret});
    CHECK(dump.size() == size);  // offsets in a minidump still point where they did
    CHECK(hits == 4);
    CHECK(dump.find(Utf16("C:\\Users\\XXXXX\\AppData")) != std::string::npos);
    CHECK(dump.find("G:\\XXXXX\\games") != std::string::npos);
    CHECK(dump.find(secret) == std::string::npos);
    CHECK(dump.find("key=" + std::string(64, 'X') + ";") != std::string::npos);
    CHECK(dump.find(Utf16(std::string(64, 'X'))) != std::string::npos);  // the secret as UTF-16, in capitals
    // Not inside other words, nor a longer folder name that starts with it.
    CHECK(dump.find("robert C:\\Users\\roberta\\y") != std::string::npos);
    CHECK(dump.substr(0, 8) == std::string("MDMP\x93\xA7\0\0", 8));
    // A short name only right after Users; a short secret is never looked for.
    std::string shortName = Utf16("C:\\Users\\al\\x") + "D:\\al\\x";
    CHECK(ScrubBytes(shortName, {"al"}, {"abc"}) == 1);
    CHECK(shortName == Utf16("C:\\Users\\XX\\x") + "D:\\al\\x");
}

TEST_CASE("An upload carries the previous start's crash dump, once", "[send-logs]") {
    const std::string previous = "2026-12-10 14:00:01.120 [INFO ] [t1] Rogue Mercenaries 0.3.7e starting";
    const std::string now = "2026-12-10 14:20:30.004 [INFO ] [t9] Rogue Mercenaries 0.3.7e starting";
    const std::vector<std::string> files = {"crash-20261209-220000.dmp", "crash-20261210-141500.dmp", "crash-20261210-140500.dmp",
                                            "notes.dmp"};
    CHECK(PickCrashDump(files, previous, now) == "crash-20261210-141500.dmp");  // the newest of the previous start
    // The previous start made none: nothing (the one before it went with its own crash).
    CHECK(PickCrashDump({"crash-20261209-220000.dmp"}, previous, now).empty());
    // A dump after this start began can't be the previous start's.
    CHECK(PickCrashDump({"crash-20261210-143000.dmp"}, previous, now).empty());
    // No previous log: nothing; no log of this start yet: from the previous start on.
    CHECK(PickCrashDump(files, "", now).empty());
    CHECK(PickCrashDump({"crash-20261210-143000.dmp"}, previous, "") == "crash-20261210-143000.dmp");
    // Only the crash report and the button carry it, never a session's own uploads in the start after the crash.
    CHECK(CarriesCrashDump(kCrash));
    CHECK(CarriesCrashDump(kButton));
    CHECK_FALSE(CarriesCrashDump(kSession));
    CHECK_FALSE(CarriesCrashDump(kPrevious));
}

TEST_CASE("A crash dump stays home when a Windows user name is not plain ASCII", "[send-logs]") {
    CHECK(ScrubbableNames({"rober", "JOHNSM~1"}));
    CHECK(ScrubbableNames({}));
    CHECK_FALSE(ScrubbableNames({"rober", "Jos\xC3\xA9"}));        // José, as UTF-8
    CHECK_FALSE(ScrubbableNames({"\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD"}));  // Иван
}

// ---- 10 MB at most ------------------------------------------------------------------------------------------------------------

TEST_CASE("Under the cap nothing is cut", "[send-logs]") {
    std::vector<Part> parts{{"logs/adapter.log", "a\n"}, {"logs/rm_events.jsonl", "{}\n"}};
    CHECK(FitToCap(parts, 10'000).empty());
    CHECK(parts.size() == 2);
    CHECK(ZipBytes(parts) == 22 + 2 * 76 + 2 * 16 + 2 * 20 + 2 + 3);
}

TEST_CASE("The cap keeps the logs whole and cuts the events first", "[send-logs]") {
    const std::string adapter = Lines(300, 100, 'a');      // 30 KB
    const std::string previous = Lines(300, 100, 'p');     // 30 KB
    const std::string events = Lines(2000, 100, 'e');      // 200 KB
    std::vector<Part> parts{{"logs/adapter.log", adapter},
                            {"logs/adapter.prev.log", previous},
                            {"logs/rm_events.jsonl", events},
                            {"logs/rm_events.1.jsonl", Lines(500, 100, '1')},
                            {"logs/rm_events.2.jsonl", Lines(500, 100, '2')},
                            {"logs/adapter-1765000000.log", Lines(100, 100, 'o')},
                            {"configs/economy.json", Lines(50, 100, 'c')}};
    const std::uint64_t cap = 150 * 1024;
    const auto notes = FitToCap(parts, cap);
    CHECK(ZipBytes(parts) <= cap);
    // The older event files went (rm_events.2 first), and the archived log next.
    CHECK(FindPart(parts, "logs/rm_events.1.jsonl") == nullptr);
    CHECK(FindPart(parts, "logs/rm_events.2.jsonl") == nullptr);
    // adapter.log and adapter.prev.log whole.
    REQUIRE(FindPart(parts, "logs/adapter.log") != nullptr);
    CHECK(FindPart(parts, "logs/adapter.log")->data == adapter);
    REQUIRE(FindPart(parts, "logs/adapter.prev.log") != nullptr);
    CHECK(FindPart(parts, "logs/adapter.prev.log")->data == previous);
    // rm_events.jsonl cut to its last part, from a line's start, its first line a JSON note of what was left out.
    const Part* cut = FindPart(parts, "logs/rm_events.jsonl");
    REQUIRE(cut != nullptr);
    CHECK(cut->data.size() < events.size());
    CHECK(cut->data.rfind("{\"event\":\"trimmed\"", 0) == 0);
    const std::string rest = cut->data.substr(cut->data.find('\n') + 1);
    CHECK(events.size() >= rest.size());
    CHECK(events.substr(events.size() - rest.size()) == rest);  // the last part, whole lines
    CHECK(nlohmann::json::parse(cut->data.substr(0, cut->data.find('\n')), nullptr, false).is_object());
    CHECK_FALSE(notes.empty());
}

TEST_CASE("Old event files go oldest first, and an event file is cut no lower than its last MB at first", "[send-logs]") {
    const auto make = [] {
        return std::vector<Part>{{"logs/adapter.log", "x\n"},
                                 {"logs/rm_events.jsonl", Lines(30000, 100, 'e')},  // about 2.9 MB
                                 {"logs/rm_events.1.jsonl", Lines(20000, 100, '1')},
                                 {"logs/rm_events.2.jsonl", Lines(20000, 100, '2')},
                                 {"logs/adapter-1765000000.log", Lines(5000, 100, 'o')}};  // an earlier start's, 500 KB
    };
    constexpr std::uint64_t kMb = 1024 * 1024;
    {
        // Room for more than the event file's last MB and the old log: the events cut only as far as needed.
        std::vector<Part> parts = make();
        const std::uint64_t cap = kMb + 600 * 1024;
        FitToCap(parts, cap);
        CHECK(ZipBytes(parts) <= cap);
        CHECK(FindPart(parts, "logs/rm_events.1.jsonl") == nullptr);
        CHECK(FindPart(parts, "logs/rm_events.2.jsonl") == nullptr);
        CHECK(FindPart(parts, "logs/adapter-1765000000.log") != nullptr);  // kept: the events' cut was enough
        REQUIRE(FindPart(parts, "logs/rm_events.jsonl") != nullptr);
        CHECK(FindPart(parts, "logs/rm_events.jsonl")->data.size() > kMb);
    }
    {
        // Less room: the events down to their last MB, then the earlier start's log goes; the events are not cut further.
        std::vector<Part> parts = make();
        const std::uint64_t cap = kMb + 300 * 1024;
        FitToCap(parts, cap);
        CHECK(ZipBytes(parts) <= cap);
        CHECK(FindPart(parts, "logs/adapter-1765000000.log") == nullptr);
        REQUIRE(FindPart(parts, "logs/rm_events.jsonl") != nullptr);
        const std::size_t events = FindPart(parts, "logs/rm_events.jsonl")->data.size();
        CHECK(events <= kMb);
        CHECK(events >= kMb - 200);
    }
}

TEST_CASE("Only when nothing else is left are the two logs cut, the previous one first", "[send-logs]") {
    std::vector<Part> parts{{"logs/adapter.log", Lines(1000, 100, 'a')}, {"logs/adapter.prev.log", Lines(1000, 100, 'p')},
                            {"extra/profile.json", Lines(100, 100, 'x')}};
    const std::uint64_t cap = 150 * 1000;
    FitToCap(parts, cap);
    CHECK(ZipBytes(parts) <= cap);
    CHECK(FindPart(parts, "extra/profile.json") == nullptr);
    REQUIRE(FindPart(parts, "logs/adapter.log") != nullptr);
    CHECK(FindPart(parts, "logs/adapter.log")->data == Lines(1000, 100, 'a'));  // the newest log whole
    REQUIRE(FindPart(parts, "logs/adapter.prev.log") != nullptr);
    CHECK(FindPart(parts, "logs/adapter.prev.log")->data.rfind("[trimmed: ", 0) == 0);
}

TEST_CASE("LastPart keeps whole lines under its size", "[send-logs]") {
    std::string data;
    for (int i = 0; i < 10; ++i) data += "line " + std::to_string(i) + std::string(12, '.') + "\n";  // 19 bytes each
    CHECK(LastPart(data, 1000, false) == data);
    const std::string kept = LastPart(data, 100, false);
    CHECK(kept.size() <= 100);
    CHECK(kept.rfind("[trimmed: the first 152 bytes were left out", 0) == 0);
    CHECK(kept.substr(kept.find('\n') + 1) == "line 8............\nline 9............\n");
    CHECK(LastPart(data, 10, false).empty());  // not even the note fits
}

// ---- the meta -----------------------------------------------------------------------------------------------------------------

TEST_CASE("Each upload's meta carries who, which build, the session and the marks", "[send-logs]") {
    Meta m;
    m.install = "1b4e28ba-2fa1-41d2-883f-0016d3cca427";
    m.steam = "Tester \xC3\xA9";  // UTF-8
    m.version = "0.3.7b";
    m.dll = "950A94A1D398785E";
    m.kind = kSession;
    m.role = "guest";
    m.partner = "Host";
    m.lobby = "109775241234567890";
    m.ended = "the run's end after arena 8";
    m.arenas = 8;
    m.tests = nlohmann::json::array({{{"id", "online-bosses#1"}, {"mark", "worked"}}});
    m.at = IsoTime(1765294212);
    const nlohmann::json json = MetaJson(m);
    for (const char* key : {"install", "steam", "version", "dll", "kind", "role", "partner", "lobby", "ended", "arenas", "tests", "at"})
        CHECK(json.contains(key));
    CHECK(json["lobby"].is_string());  // decimal text: a 64-bit id survives JavaScript
    CHECK(json["arenas"] == 8);
    CHECK(json["tests"][0]["mark"] == "worked");
    CHECK(json["at"] == "2025-12-09T15:30:12Z");
    const std::string text = MetaText(json);
    CHECK(text.find('\n') == std::string::npos);
    CHECK(nlohmann::json::parse(text) == json);
    // Bad UTF-8 in a name is replaced rather than thrown on.
    m.steam = std::string("bad \xFF name");
    CHECK_NOTHROW(MetaText(MetaJson(m)));
}

TEST_CASE("Base64 and the UTC time", "[send-logs]") {
    CHECK(Base64("").empty());
    CHECK(Base64("f") == "Zg==");
    CHECK(Base64("fo") == "Zm8=");
    CHECK(Base64("foo") == "Zm9v");
    CHECK(Base64("foobar") == "Zm9vYmFy");
    CHECK(Base64(std::string("\xFF\x00\x10", 3)) == "/wAQ");
    CHECK(IsoTime(0) == "1970-01-01T00:00:00Z");
    CHECK(IsoTime(951782400) == "2000-02-29T00:00:00Z");
    CHECK(IsoTime(1796830212, true) == "2026-12-09");
}

TEST_CASE("The install's id is a version 4 UUID", "[send-logs]") {
    std::uint8_t random[16];
    for (int i = 0; i < 16; ++i) random[i] = static_cast<std::uint8_t>(0xF0 + i);
    const std::string id = Uuid(random);
    CHECK(id.size() == 36);
    CHECK(id[14] == '4');
    CHECK((id[19] == '8' || id[19] == '9' || id[19] == 'a' || id[19] == 'b'));
    CHECK(ValidUuid(id));
    CHECK_FALSE(ValidUuid(""));
    CHECK_FALSE(ValidUuid(id.substr(1)));
    CHECK_FALSE(ValidUuid("zb4e28ba-2fa1-41d2-883f-0016d3cca427"));
}

// ---- the service's answers ----------------------------------------------------------------------------------------------------

TEST_CASE("The service's answers: sent, dropped, not today, tried again", "[send-logs]") {
    Reply r = ReadReply(201, R"({"code":"K7Q2","id":"abc"})");
    CHECK(r.answer == Answer::Sent);
    CHECK(r.code == "K7Q2");
    CHECK(r.id == "abc");
    r = ReadReply(400, R"({"error":"meta is not JSON"})");
    CHECK(r.answer == Answer::Drop);
    CHECK(r.why == "meta is not JSON");
    CHECK(ReadReply(400, "").answer == Answer::Drop);
    CHECK(ReadReply(413, "").answer == Answer::Drop);
    CHECK(ReadReply(429, "").answer == Answer::NotToday);
    CHECK(ReadReply(500, "").answer == Answer::Retry);
    CHECK(ReadReply(404, "").answer == Answer::Retry);  // not deployed yet: kept for later
    r = ReadReply(0, "", "no connection (error 12007)");
    CHECK(r.answer == Answer::Retry);
    CHECK(r.why == "no connection (error 12007)");
}

// ---- the outbox ---------------------------------------------------------------------------------------------------------------

TEST_CASE("The outbox keeps five, the oldest dropped", "[send-logs]") {
    const std::string a = EntryName(1796830212123, kSession);
    CHECK(a == "20261209-153012-123-session");
    CHECK(EntryKind(a) == kSession);
    CHECK(EntryKind(EntryName(1796830212000, kButton)) == kButton);
    CHECK(EntryKind("20261209-153012-123-other").empty());
    CHECK(Automatic(kSession));
    CHECK(Automatic(kCrash));
    CHECK(Automatic(kPrevious));
    CHECK_FALSE(Automatic(kButton));
    std::vector<std::string> names;
    for (int i = 0; i < 7; ++i) names.push_back(EntryName(1796830212000 + i * 1000, i % 2 ? kCrash : kSession));
    const auto drop = Overflow(names);
    REQUIRE(drop.size() == 2);
    CHECK(drop[0] == names[0]);
    CHECK(drop[1] == names[1]);
    CHECK(Overflow({names[0], names[1]}).empty());
}

// ---- a crash, from the previous start's log -------------------------------------------------------------------------------

TEST_CASE("The previous start's log says whether it crashed", "[send-logs]") {
    CHECK_FALSE(ReadPreviousLog("").known);
    LastExit e = ReadPreviousLog("[I] started\n[I] process detach (process exit)\n");
    CHECK(e.known);
    CHECK_FALSE(e.crashed);
    e = ReadPreviousLog("[I] started\n[E] UNHANDLED exception 0xC0000005 at 00A1B2C3 (re5dx9.exe+0x61B2C3) info=[00000000 0000001C] eax=0\n");
    CHECK(e.crashed);
    CHECK(e.why == "the game crashed: UNHANDLED exception 0xC0000005 at 00A1B2C3 (re5dx9.exe+0x61B2C3)");
    e = ReadPreviousLog("[E] game fatal error (the game shows it and exits): Out of memory\n[I] process detach (process exit)\n");
    CHECK(e.crashed);
    CHECK(e.why == "the game's fatal error: Out of memory");
    e = ReadPreviousLog("[W] hang watchdog: no frame for 5000 ms\n");
    CHECK(e.crashed);
    CHECK(e.why.find("froze") != std::string::npos);
    e = ReadPreviousLog("[W] hang watchdog: no frame for 5000 ms\n[W] hang watchdog: frames again after 6000 ms\n");
    CHECK(e.crashed);
    CHECK(e.why.find("without its exit") != std::string::npos);
}

// ---- names in the lobby -------------------------------------------------------------------------------------------------------

TEST_CASE("A Steam name goes through the lobby's member data and back", "[send-logs]") {
    for (const std::string name : {std::string("Plain"), std::string("100% \xE2\x98\x85 Jos\xC3\xA9"), std::string("tab\there")}) {
        const std::string encoded = EncodeName(name);
        for (const char c : encoded) CHECK((c >= 0x20 && c <= 0x7E));
        CHECK(DecodeName(encoded) == name);
    }
    CHECK(EncodeName(std::string(300, 'x')).size() == 128);
    CHECK(DecodeName("50%") == "50%");    // a lone percent stays
    CHECK(DecodeName("%4") == "%4");
    CHECK(DecodeName("%41%42") == "AB");
}

// ---- an online session --------------------------------------------------------------------------------------------------------

namespace {
SessionTick Menus() {
    SessionTick t;
    t.atMenus = true;
    return t;
}
SessionTick Fight(int arena, std::uint64_t lobby = 42) {
    SessionTick t;
    t.inMatch = t.online = true;
    t.host = true;
    t.lobby = lobby;
    t.partner = "Partner";
    t.arena = arena;
    t.fighting = true;
    return t;
}
}  // namespace

TEST_CASE("A session runs from its first match to the menus, with what came of it", "[send-logs]") {
    SessionWatch w;
    CHECK(w.Observe(Menus()) == SessionWatch::Step::None);
    SessionTick lobby = Menus();
    lobby.online = true;  // ONLINE CO-OP's lobby: not a session yet
    CHECK(w.Observe(lobby) == SessionWatch::Step::None);
    CHECK(w.Observe(Fight(1)) == SessionWatch::Step::Started);
    CHECK(w.Observe(Fight(1)) == SessionWatch::Step::None);
    CHECK(w.Observe(Fight(2)) == SessionWatch::Step::Changed);
    SessionTick travel;  // between maps: online, no match, not the menus
    travel.online = true;
    CHECK(w.Observe(travel) == SessionWatch::Step::None);
    SessionTick wipe = Fight(3);
    wipe.fighting = false;
    wipe.wipe = true;
    CHECK(w.Observe(Fight(3)) == SessionWatch::Step::Changed);
    CHECK(w.Observe(wipe) == SessionWatch::Step::Changed);
    CHECK(w.Observe(Menus()) == SessionWatch::Step::Ended);
    const Session& s = w.session();
    CHECK(s.host);
    CHECK(s.lobby == 42);
    CHECK(s.partner == "Partner");
    CHECK(s.arenas == std::vector<int>{1, 2, 3});
    CHECK(s.ended == "a team wipe at arena 3");
    CHECK(WorthSending(s));
    CHECK_FALSE(w.active());
    CHECK(w.Observe(Menus()) == SessionWatch::Step::None);
}

TEST_CASE("A session's end: the run's end outranks a stop, and leaving says after which arena", "[send-logs]") {
    SessionWatch w;
    w.Observe(Fight(1));
    SessionTick stop = Fight(1);
    stop.fighting = false;
    stop.stopped = "Connection or mod compatibility was lost.";
    w.Observe(stop);
    CHECK(w.session().ended == "stopped at arena 1: Connection or mod compatibility was lost.");
    SessionTick end = Fight(1);
    end.finished = true;
    w.Observe(end);
    CHECK(w.session().ended == "the run's end after arena 1");
    w.Observe(stop);  // a lower one never replaces it
    CHECK(w.session().ended == "the run's end after arena 1");
    CHECK(w.Observe(Menus()) == SessionWatch::Step::Ended);

    SessionWatch left;
    left.Observe(Fight(2));
    CHECK(left.Observe(Menus()) == SessionWatch::Step::Ended);
    CHECK(left.session().ended == "left after arena 2");

    // A match that never reached its fight: nothing worth sending.
    SessionWatch none;
    SessionTick loading = Fight(1);
    loading.fighting = false;
    none.Observe(loading);
    CHECK(none.Observe(Menus()) == SessionWatch::Step::Ended);
    CHECK(none.session().ended == "left before an arena");
    CHECK_FALSE(WorthSending(none.session()));
}

TEST_CASE("Another lobby ends the session; the game closing on one is said at the next start", "[send-logs]") {
    SessionWatch w;
    w.Observe(Fight(1, 42));
    CHECK(w.Observe(Fight(1, 43)) == SessionWatch::Step::Ended);
    CHECK(w.session().ended == "left for another lobby after arena 1");
    CHECK(w.Observe(Fight(1, 43)) == SessionWatch::Step::Started);

    // The marker kept while it runs, read back at the next start.
    const Session s = SessionFromJson(nlohmann::json::parse(SessionJson(w.session()).dump()));
    CHECK(s.lobby == 43);
    CHECK(s.host);
    CHECK(s.arenas == std::vector<int>{1});
    CHECK(SessionWatch::ClosedOn(s) == "the game closed during the session (arena 1)");
    Session ended = s;
    ended.ended = "a team wipe at arena 1";
    CHECK(SessionWatch::ClosedOn(ended) == "a team wipe at arena 1; the game closed before its logs went");
    // A lobby id past 2^53 survives (decimal text).
    Session big;
    big.lobby = 109775241234567890ull;
    CHECK(SessionFromJson(SessionJson(big)).lobby == 109775241234567890ull);
    CHECK(SessionFromJson(nlohmann::json::parse(R"({"lobby":"12x"})")).lobby == 0);
}

// 2026-12-09 evening: both hosts' uploads said "guest" (the host knows it hosts a few seconds into its first match) and no
// lobby was read on either PC, so the desk showed "? hosts" and "host: not sent" for every session. The arena's epoch,
// the same on both PCs, pairs the two sides when the lobby is unknown.
TEST_CASE("A host known late is a host; the first arena's epoch pairs the sides when no lobby was read", "[send-logs]") {
    SessionWatch w;
    SessionTick first;
    first.inMatch = first.online = true;  // the first match tick: neither the role nor the epoch known yet
    CHECK(w.Observe(first) == SessionWatch::Step::Started);
    CHECK_FALSE(w.session().host);
    CHECK(PairKey(w.session()).empty());
    SessionTick armed = first;
    armed.host = true;
    armed.epoch = 139095929226866ull;
    CHECK(w.Observe(armed) == SessionWatch::Step::Changed);
    CHECK(w.session().host);
    CHECK(w.session().epoch == 139095929226866ull);
    CHECK(PairKey(w.session()) == "139095929226866");
    SessionTick next = armed;
    next.host = false;               // a read that misses it later does not make it a guest again
    next.epoch = 139095929226867ull;  // the next arena's epoch: the session keeps its first
    CHECK(w.Observe(next) == SessionWatch::Step::None);
    CHECK(w.session().host);
    CHECK(w.session().epoch == 139095929226866ull);
    // Kept across a closed game (the session file) and a lobby, when read, still the key.
    const Session back = SessionFromJson(SessionJson(w.session()));
    CHECK(back.host);
    CHECK(back.epoch == 139095929226866ull);
    Session withLobby = back;
    withLobby.lobby = 109775241234567890ull;
    CHECK(PairKey(withLobby) == "109775241234567890");
    CHECK(SessionFromJson(nlohmann::json::parse(R"({"epoch":"12x"})")).epoch == 0);
}
