// Better join, its Steam half (adapters/re5/src/online_invite.h; desk better-join, the Better join workshop 2026-12-24): a
// friend's Steam invite heard on any screen, Steam's JOIN GAME, and RE5 started by Steam for a lobby.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/online_invite.h"

namespace oi = rmre5::onlineinvite;

namespace {
constexpr std::uint64_t kLobby = 109775243084938765ull;  // a chat (lobby) id: type 8, universe 1
constexpr std::uint64_t kOther = 109775243084938766ull;
constexpr std::uint64_t kFriend = 76561198000000001ull;

oi::Facts RogueLobby(int members) {
    oi::Facts f;
    f.known = true;
    f.rogue = true;
    f.members = members;
    f.stage = 0;
    f.arena = "Public Assembly";
    f.arenas = 4;
    f.character = "Chris";
    f.skin = "S.T.A.R.S.";
    return f;
}
}  // namespace

TEST_CASE("an invite heard twice by RE5's listener and the mod's own callback is one invite") {
    oi::Kept kept;
    CHECK(oi::MergeHeard(kept, kLobby, kFriend, oi::How::Invited, 10.0) == oi::Merge::New);
    CHECK(kept.lobby == kLobby);
    CHECK(kept.how == oi::How::Invited);
    // The player accepts it in Steam a second later: the same invite, said yes to.
    CHECK(oi::MergeHeard(kept, kLobby, 0, oi::How::Accepted, 11.0) == oi::Merge::Same);
    CHECK(kept.how == oi::How::Accepted);
    CHECK(kept.from == kFriend);
    CHECK(kept.heardAt == 10.0);
    // A later "invited" never takes the yes back within the window.
    CHECK(oi::MergeHeard(kept, kLobby, kFriend, oi::How::Invited, 11.5) == oi::Merge::Same);
    CHECK(kept.how == oi::How::Accepted);
}

TEST_CASE("the same lobby later asks again, another lobby replaces it") {
    oi::Kept kept;
    oi::MergeHeard(kept, kLobby, kFriend, oi::How::Invited, 10.0);
    CHECK(oi::MergeHeard(kept, kLobby, 0, oi::How::Accepted, 60.0) == oi::Merge::Again);
    CHECK(kept.how == oi::How::Accepted);
    CHECK(kept.from == kFriend);  // the friend stays known
    CHECK(kept.heardAt == 60.0);
    CHECK(oi::MergeHeard(kept, kOther, 0, oi::How::Invited, 61.0) == oi::Merge::New);
    CHECK(kept.lobby == kOther);
    CHECK(kept.from == 0);
    CHECK(oi::MergeHeard(kept, 0, kFriend, oi::How::Accepted, 62.0) == oi::Merge::Same);  // no lobby: nothing
    CHECK(kept.lobby == kOther);
}

TEST_CASE("an invite waits five minutes") {
    oi::Kept kept;
    oi::MergeHeard(kept, kLobby, kFriend, oi::How::Invited, 100.0);
    CHECK_FALSE(oi::Expired(kept, 100.0 + oi::kKeepSeconds));
    CHECK(oi::Expired(kept, 100.0 + oi::kKeepSeconds + 0.1));
    CHECK(oi::SecondsLeft(kept, 100.0) == 300);
    CHECK(oi::SecondsLeft(kept, 399.5) == 1);
    CHECK(oi::SecondsLeft(kept, 401.0) == 0);
    CHECK_FALSE(oi::Expired(oi::Kept{}, 1e9));
}

TEST_CASE("the box opens in the menus, a solo run gets the note, an online run and lobby wait") {
    CHECK(oi::WhereNow(false, false, true, true) == oi::Where::Menus);
    CHECK(oi::WhereNow(false, false, true, false) == oi::Where::OtherMenu);
    CHECK(oi::WhereNow(true, false, true, false) == oi::Where::SoloRun);
    CHECK(oi::WhereNow(true, true, false, false) == oi::Where::OnlineRun);
    CHECK(oi::WhereNow(false, false, false, true) == oi::Where::OnlineEntry);
    CHECK(oi::ShowFor(oi::Where::Menus) == oi::Show::Card);
    CHECK(oi::ShowFor(oi::Where::SoloRun) == oi::Show::RunNote);
    CHECK(oi::ShowFor(oi::Where::OnlineRun) == oi::Show::Wait);  // never pulled out of an online run
    CHECK(oi::ShowFor(oi::Where::OnlineEntry) == oi::Show::Wait);
    CHECK(oi::ShowFor(oi::Where::OtherMenu) == oi::Show::Wait);
    CHECK(oi::NoteFor(oi::Where::Menus, "Grindin").empty());
    CHECK(oi::NoteFor(oi::Where::SoloRun, "Grindin") == "Steam invite from Grindin: pause to answer it (the RUN card).");
    CHECK(oi::NoteFor(oi::Where::OnlineRun, "").find("a friend") != std::string::npos);
}

TEST_CASE("JOIN is shut for a full lobby, another version, other files and a lobby that is not Rogue's") {
    CHECK(oi::CanJoin(oi::Facts{}) == oi::Can::Join);  // not read yet: the invite's own check still stands
    CHECK(oi::CanJoin(RogueLobby(1)) == oi::Can::Join);
    CHECK(oi::CanJoin(RogueLobby(2)) == oi::Can::Full);
    oi::Facts other = RogueLobby(1);
    other.otherVersion = true;
    other.version = "0.4.0";
    CHECK(oi::CanJoin(other) == oi::Can::OtherVersion);
    CHECK(oi::CanLine(oi::Can::OtherVersion, "0.4.0") == "They play version 0.4.0: you both need the same version.");
    oi::Facts files = RogueLobby(1);
    files.otherFiles = true;
    CHECK(oi::CanJoin(files) == oi::Can::OtherFiles);
    oi::Facts plain = RogueLobby(1);
    plain.rogue = false;
    CHECK(oi::CanJoin(plain) == oi::Can::NotRogue);
}

TEST_CASE("the box says who, where, the run and the seats") {
    CHECK(oi::Header(oi::How::Invited, "Grindin") == "GRINDIN INVITES YOU");
    CHECK(oi::Header(oi::How::Accepted, "Grindin") == "JOIN GRINDIN'S GAME?");
    CHECK(oi::Header(oi::How::Started, "") == "JOINING A FRIEND'S GAME");
    oi::Facts f = RogueLobby(1);
    f.ascension = 3;
    f.unranked = true;
    CHECK(oi::RunLine(f) == "4-ARENA RUN   ASCENSION 3   UNRANKED");
    f.savedArena = 5;
    CHECK(oi::RunLine(f) == "SAVED RUN, ARENA 5   ASCENSION 3   UNRANKED");
    f.daily = true;
    CHECK(oi::RunLine(f).rfind("CO-OP DAILY", 0) == 0);
    CHECK(oi::SeatsLine(RogueLobby(1)) == "1 OF 2 PLAYERS");
    CHECK(oi::SeatsLine(RogueLobby(2)) == "FULL: 2 OF 2 PLAYERS");
    CHECK(oi::SeatsLine(oi::Facts{}).empty());
    const std::string text = oi::CardText(RogueLobby(1), oi::How::Invited, 0);
    CHECK(text == "CHRIS (S.T.A.R.S.)   PUBLIC ASSEMBLY\n4-ARENA RUN\n1 OF 2 PLAYERS");
    CHECK(oi::CardText(oi::Facts{}, oi::How::Invited, 0) == "Reading their lobby...");
    CHECK(oi::CardText(RogueLobby(2), oi::How::Accepted, 3).find("Their lobby is full.") != std::string::npos);
    CHECK(oi::CardText(RogueLobby(2), oi::How::Accepted, 3).find("Joining by itself") == std::string::npos);
}

TEST_CASE("a yes already said in Steam joins by itself after its count, B stays") {
    CHECK_FALSE(oi::GoesByItself(oi::How::Invited, oi::Can::Join));  // a friend's invite waits for A
    CHECK(oi::GoesByItself(oi::How::Accepted, oi::Can::Join));
    CHECK(oi::GoesByItself(oi::How::Started, oi::Can::Join));
    CHECK_FALSE(oi::GoesByItself(oi::How::Accepted, oi::Can::Full));
    CHECK(oi::GoLeft(10.0, 10.0) == oi::kGoSeconds);
    CHECK(oi::GoLeft(10.0, 14.5) == 1);
    CHECK(oi::GoLeft(10.0, 15.0) == 0);
    CHECK(oi::CardText(RogueLobby(1), oi::How::Accepted, 4).find("Joining by itself in 4 s. B stays in the menus.") != std::string::npos);
}

TEST_CASE("Steam's start for a lobby: +connect_lobby with or without its id") {
    CHECK_FALSE(oi::ConnectLobbyArg("re5dx9.exe").asked);
    // RE5's Launcher.exe passes only its first argument on: the id is lost.
    const oi::StartArg alone = oi::ConnectLobbyArg("\"G:\\Games\\re5dx9.exe\" +connect_lobby");
    CHECK(alone.asked);
    CHECK(alone.lobby == 0);
    const oi::StartArg id = oi::ConnectLobbyArg("re5dx9.exe +connect_lobby 109775243084938765 -other");
    CHECK(id.asked);
    CHECK(id.lobby == kLobby);
    CHECK(oi::ConnectLobbyArg("re5dx9.exe +connect_lobby \"109775243084938765\"").lobby == kLobby);
    CHECK(oi::ConnectLobbyArg("re5dx9.exe +connect_lobby 1234x").lobby == 0);
    CHECK(oi::ConnectLobbyArg("re5dx9.exe +connect_lobby 99999999999999999999999").lobby == 0);  // too long
    CHECK(oi::LobbyId(kLobby));
    CHECK_FALSE(oi::LobbyId(kFriend));  // a person, not a lobby
    CHECK_FALSE(oi::LobbyId(0));
}

TEST_CASE("a NOT NOW'd invite says no more notes; the friends' list keeps 5 minutes") {
    using oi::Where;
    // Once per place the box can't open.
    CHECK(oi::NoteDue(Where::OtherMenu, Where::Menus, false, false));
    CHECK_FALSE(oi::NoteDue(Where::OtherMenu, Where::OtherMenu, false, false));
    CHECK(oi::NoteDue(Where::OnlineRun, Where::OtherMenu, false, false));
    // Never in the menus (the box is there).
    CHECK_FALSE(oi::NoteDue(Where::Menus, Where::OtherMenu, false, false));
    // NOT NOW (B, or the RUN card's): no note anywhere after it.
    CHECK_FALSE(oi::NoteDue(Where::OtherMenu, Where::Menus, true, false));
    CHECK_FALSE(oi::NoteDue(Where::SoloRun, Where::Menus, true, false));
    CHECK_FALSE(oi::NoteDue(Where::OnlineEntry, Where::Menus, true, false));
    // The RUN card's JOIN taken: the join follows at the menus, no note on the way.
    CHECK_FALSE(oi::NoteDue(Where::OtherMenu, Where::SoloRun, false, true));

    CHECK_FALSE(oi::ListExpired(-1.0, 1000.0));
    CHECK_FALSE(oi::ListExpired(10.0, 10.0 + oi::kKeepSeconds));
    CHECK(oi::ListExpired(10.0, 10.0 + oi::kKeepSeconds + 0.5));
}

TEST_CASE("A trial invitation stays open for the third and fourth player", "[online][trial]") {
    auto f = RogueLobby(2);
    f.trial = true;
    CHECK(oi::CanJoin(f) == oi::Can::Join);
    f.members = 3;
    CHECK(oi::CanJoin(f) == oi::Can::Join);
    CHECK(oi::SeatsLine(f) == "3 OF 4 PLAYERS");
    f.starting = true;
    CHECK(oi::CanJoin(f) == oi::Can::Starting);
    CHECK_FALSE(oi::GoesByItself(oi::How::Accepted, oi::CanJoin(f)));
    f.starting = false;
    CHECK(oi::CanJoin(f) == oi::Can::Join);
    f.members = 4;
    CHECK(oi::CanJoin(f) == oi::Can::Full);
    f.members = 2;
    f.daily = true;
    CHECK(oi::CanJoin(f) == oi::Can::Full);
}
