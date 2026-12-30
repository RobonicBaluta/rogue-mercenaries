// A loader for your own animation edits (rm/motion_edits.h; roadmap a-loader-for-your-animation-edits, the user's pick on the
// Next Improvements workshop, A3: "The mods folder takes your edited motion lists. The mod ships only what you changed and
// builds the file from the player's own game at start"): SHA-256, the edit made from two lists and put back on the base, its
// file read as a download from anyone, which list a file names, one edit a list, and the edited list a player's own.
#include <algorithm>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/costume_looks.h"
#include "rm/chris_hook.h"
#include "rm/effects.h"
#include "rm/motion_edits.h"

using namespace rm;
using rm::motionedit::Bytes;
namespace me = rm::motionedit;

TEST_CASE("the Hook carries through contact without retiming the move or other players", "[motion_edits]") {
    namespace hook = rm::chris_hook;
    CHECK(hook::Outfit("chris_bsaa"));
    CHECK_FALSE(hook::Outfit("josh_bsaa"));
    CHECK_FALSE(hook::Outfit("leon_dsc"));
    CHECK(hook::SourceFrame(15, 24) > 24);
    CHECK(hook::SourceFrame(6, 24) < 24);
    CHECK(hook::SourceFrame(6, 34) == 34);
    CHECK(hook::SourceFrame(8, 40) < 35);
    for (int bone = 1; bone <= 15; ++bone) {
        CHECK(hook::SourceFrame(bone, 0) == 0);
        CHECK(hook::SourceFrame(bone, 85) == 85);
        for (int i = 1; i < 86; ++i) REQUIRE(hook::SourceFrame(bone, i) > hook::SourceFrame(bone, i - 1));
    }
    const std::string path = looks::MovesFolder("chris_bsaa") + "\\pl00action";
    CHECK(hook::Playing(path + "_hook12", 0x12, 86));
    CHECK_FALSE(hook::Playing(path + "_hook12", 0x0A, 110));
    CHECK_FALSE(hook::Playing(path + "_hook12", 0x0A, 86));
    CHECK_FALSE(hook::Playing(hook::kAction, 0x0A, 86));
    CHECK(hook::Playing(path + "_hook0a", 0x0A, 86));
    Bytes custom(1698524, 0x7F);
    const Bytes saved = custom;
    CHECK(hook::Polish(custom) == -1);
    CHECK(custom == saved);
}

namespace {

void Put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
}
std::uint32_t Get32(const Bytes& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) | (static_cast<std::uint32_t>(b[at + 2]) << 16) |
           (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

Bytes Text(std::string_view s) { return Bytes(s.begin(), s.end()); }

// A list laid out as the game's: "LMT\0", version 51, 256 slots of pointers from +8, slots 0-9 empty (as Chris's), then each
// motion: a 48-byte header (its frame count at +8) and data of its own.
Bytes List(std::uint32_t seed, const std::vector<std::uint32_t>& frames) {
    std::mt19937 rng(seed);
    Bytes b(8 + 256 * 4, 0);
    std::memcpy(b.data(), "LMT\0", 4);
    b[4] = 51;
    b[6] = 0;
    b[7] = 1;  // 256
    for (std::size_t m = 0; m < frames.size(); ++m) {
        const std::size_t at = b.size();
        Put32(b, 8 + 4 * (10 + m), static_cast<std::uint32_t>(at));
        b.resize(at + 48 + 300 + 17 * m, 0);
        Put32(b, at + 8, frames[m]);
        for (std::size_t i = at + 48; i < b.size(); ++i) b[i] = static_cast<std::uint8_t>(rng());
    }
    return b;
}

void Swap(Bytes& b, int x, int y) {
    const std::uint32_t px = Get32(b, 8 + 4 * static_cast<std::size_t>(x)), py = Get32(b, 8 + 4 * static_cast<std::size_t>(y));
    Put32(b, 8 + 4 * static_cast<std::size_t>(x), py);
    Put32(b, 8 + 4 * static_cast<std::size_t>(y), px);
}

const std::string kAction = "pawn\\pl\\pl00\\motion\\pl00action";

}  // namespace

TEST_CASE("motion edits: SHA-256 gives the standard's digests", "[motion-edits]") {
    CHECK(me::Hex(me::Sha256(Bytes{})) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(me::Hex(me::Sha256(Text("abc"))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(me::Hex(me::Sha256(Text("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(me::Hex(me::Sha256(Bytes(1000000, 'a'))) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    // Lengths about a block's end (55, 56, 63, 64 bytes: one padding block or two).
    for (const std::size_t n : {55u, 56u, 63u, 64u, 65u}) CHECK(me::Sha256(Bytes(n, 7)) != me::Sha256(Bytes(n + 1, 7)));
    CHECK(me::Hex(me::Sha256(Text("abc")), 8) == "ba7816bf");
}

TEST_CASE("motion edits: a slot swap carries 8 bytes of its own and gives the list back", "[motion-edits]") {
    // The walkthrough's swap: Chris's Hook (raw 10, 86 frames) and Straight (raw 18, 110 frames).
    const Bytes base = List(1, {86, 85, 131, 100, 201, 155, 176, 81, 110});
    Bytes edited = base;
    Swap(edited, 10, 18);
    const me::Edit edit = me::Make(kAction, base, edited);
    CHECK(edit.list_path == kAction);
    CHECK(edit.base_size == base.size());
    CHECK(edit.result_size == edited.size());
    // At most the two pointers' 8 bytes: bytes of a pointer that stay the same are copied.
    CHECK(me::AddedBytes(edit) <= 8);
    CHECK(me::AddedBytes(edit) >= 2);
    CHECK(edit.ops.size() == 5);  // copy, a pointer's bytes, copy, the other's, copy
    const auto made = me::Apply(edit, base);
    REQUIRE(made.has_value());
    CHECK(*made == edited);
    // Its file is small, and reads back as the same edit.
    const Bytes file = me::Write(edit);
    CHECK(file.size() < 160);
    std::string why;
    const auto read = me::Read(file, &why);
    INFO(why);
    REQUIRE(read.has_value());
    CHECK(read->list_path == kAction);
    CHECK(read->base == edit.base);
    CHECK(read->result == edit.result);
    CHECK(read->ops.size() == edit.ops.size());
    CHECK(me::Apply(*read, base) == edited);
    // What changed, slot by slot.
    const auto changes = me::SlotChanges(base, edited);
    REQUIRE(changes.size() == 2);
    CHECK(changes[0].slot == 10);
    CHECK(changes[0].frames_before == 86);
    CHECK(changes[0].frames_after == 110);
    CHECK(changes[0].moved);
    CHECK(changes[1].slot == 18);
    CHECK(me::DescribeSlots(changes) == "raw slots 10 (86 -> 110 frames), 18 (110 -> 86 frames)");
    CHECK(me::DescribeSlots({}) == "no slot points elsewhere or changed length");
    CHECK(me::SlotChanges(base, base).empty());
    CHECK(me::SlotChanges(Bytes(40, 1), edited).empty());  // not a list
    CHECK(me::IsMotionList(base));
    CHECK_FALSE(me::IsMotionList(Bytes{'L', 'M', 'T'}));
}

TEST_CASE("motion edits: a list saved whole with its motions moved copies their data still", "[motion-edits]") {
    // A motion grown by 200 bytes in the middle (a trimmed move written back longer), every later motion moved and its pointer
    // changed with it: the moved data is copied from the base, only the new bytes and the pointers are the edit's own.
    const Bytes base = List(2, {86, 85, 131, 100, 201, 155, 176, 81, 110});
    const std::size_t m3 = Get32(base, 8 + 4 * 13);
    const std::size_t m4 = Get32(base, 8 + 4 * 14);
    Bytes edited(base.begin(), base.begin() + static_cast<std::ptrdiff_t>(m4));
    std::mt19937 rng(9);
    for (int i = 0; i < 200; ++i) edited.push_back(static_cast<std::uint8_t>(rng()));
    edited.insert(edited.end(), base.begin() + static_cast<std::ptrdiff_t>(m4), base.end());
    for (int slot = 14; slot <= 18; ++slot) Put32(edited, 8 + 4 * static_cast<std::size_t>(slot), Get32(base, 8 + 4 * static_cast<std::size_t>(slot)) + 200);
    Put32(edited, m3 + 8, 160);  // raw 13 now 160 frames
    const me::Edit edit = me::Make(kAction, base, edited);
    CHECK(me::AddedBytes(edit) <= 200 + 5 * 4 + 4 + 8);
    CHECK(me::AddedBytes(edit) >= 200);
    CHECK(me::Apply(edit, base) == edited);
    const auto changes = me::SlotChanges(base, edited);
    REQUIRE(changes.size() == 6);
    CHECK(changes[0].slot == 13);
    CHECK(changes[0].frames_after == 160);
    CHECK_FALSE(changes[0].moved);
    CHECK(changes[1].slot == 14);
    CHECK(changes[1].moved);
    CHECK(changes[1].frames_before == changes[1].frames_after);
    CHECK(me::DescribeSlots({changes[1]}) == "raw slot 14 (201 frames, its motion moved)");
}

TEST_CASE("motion edits: any edit gives its list back exactly (random lists and changes)", "[motion-edits]") {
    std::mt19937 rng(20261213);
    for (int round = 0; round < 60; ++round) {
        Bytes base(static_cast<std::size_t>(rng() % 6000));
        for (auto& b : base) b = static_cast<std::uint8_t>(rng() % (round % 3 == 0 ? 4 : 256));  // some low-entropy lists
        Bytes edited = base;
        const int changes = static_cast<int>(rng() % 8);
        for (int c = 0; c < changes; ++c) {
            const std::size_t at = edited.empty() ? 0 : rng() % edited.size();
            switch (rng() % 4) {
                case 0:
                    if (!edited.empty()) edited[at] ^= static_cast<std::uint8_t>(1 + rng() % 255);
                    break;
                case 1:
                    edited.insert(edited.begin() + static_cast<std::ptrdiff_t>(at), static_cast<std::size_t>(rng() % 90), static_cast<std::uint8_t>(rng()));
                    break;
                case 2:
                    edited.erase(edited.begin() + static_cast<std::ptrdiff_t>(at),
                                 edited.begin() + static_cast<std::ptrdiff_t>(std::min(edited.size(), at + rng() % 120)));
                    break;
                default: {  // a block moved to the end
                    const std::size_t n = std::min<std::size_t>(edited.size() - at, rng() % 400);
                    Bytes block(edited.begin() + static_cast<std::ptrdiff_t>(at), edited.begin() + static_cast<std::ptrdiff_t>(at + n));
                    edited.erase(edited.begin() + static_cast<std::ptrdiff_t>(at), edited.begin() + static_cast<std::ptrdiff_t>(at + n));
                    edited.insert(edited.end(), block.begin(), block.end());
                }
            }
        }
        INFO("round " << round << ": base " << base.size() << ", edited " << edited.size());
        const me::Edit edit = me::Make(kAction, base, edited);
        CHECK(me::AddedBytes(edit) <= edited.size());
        const auto read = me::Read(me::Write(edit));
        REQUIRE(read.has_value());
        CHECK(me::Apply(*read, base) == edited);
    }
}

TEST_CASE("motion edits: an edit goes only on the copy it was made from", "[motion-edits]") {
    const Bytes base = List(3, {86, 85, 131, 100, 201, 155, 176, 81, 110});
    Bytes edited = base;
    Swap(edited, 10, 18);
    const me::Edit edit = me::Make(kAction, base, edited);
    CHECK(me::Fits(edit, base));
    // Warrior's longer pl00action, or a costume mod's own: another copy. Refused, and why.
    const Bytes other = List(4, {86, 85, 131, 100, 201, 155, 176, 81, 110, 70});
    std::string why;
    CHECK_FALSE(me::Fits(edit, other));
    CHECK_FALSE(me::Apply(edit, other, &why).has_value());
    CHECK(why.find("another copy") != std::string::npos);
    // The same size, one byte other: refused too (the digest, not the size alone).
    Bytes near = base;
    near.back() ^= 1;
    CHECK_FALSE(me::Apply(edit, near).has_value());
    // An edit whose ops were changed makes another list than it names: refused.
    me::Edit bent = edit;
    REQUIRE_FALSE(bent.added.empty());
    bent.added[0] ^= 0xFF;
    why.clear();
    CHECK_FALSE(me::Apply(bent, base, &why).has_value());
    CHECK(why.find("not the one the edit names") != std::string::npos);
}

TEST_CASE("motion edits: a file from anyone is read only when every size and range holds", "[motion-edits]") {
    const Bytes base = List(5, {86, 85, 131});
    Bytes edited = base;
    Swap(edited, 10, 12);
    edited.push_back(0x42);
    const Bytes file = me::Write(me::Make(kAction, base, edited));
    REQUIRE(me::Read(file).has_value());
    // Cut anywhere: never read, never a fault.
    for (std::size_t n = 0; n < file.size(); ++n) CHECK_FALSE(me::Read(Bytes(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n))).has_value());
    // A byte more at its end.
    Bytes longer = file;
    longer.push_back(0);
    std::string why;
    CHECK_FALSE(me::Read(longer, &why).has_value());
    CHECK(why.find("after its last op") != std::string::npos);
    // Another start, another version.
    Bytes magic = file;
    magic[0] = 'X';
    CHECK_FALSE(me::Read(magic, &why).has_value());
    CHECK(why.find("not an edit file") != std::string::npos);
    Bytes version = file;
    version[4] = 2;
    CHECK_FALSE(me::Read(version, &why).has_value());
    CHECK(why.find("version 2") != std::string::npos);
    // Every single byte changed in turn: read or not, never a fault, and what reads either makes its list or is refused.
    for (std::size_t i = 0; i < file.size(); ++i) {
        for (const std::uint8_t x : {std::uint8_t{0x01}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
            Bytes bent = file;
            bent[i] ^= x;
            const auto e = me::Read(bent);
            if (!e) continue;
            const auto made = me::Apply(*e, base);
            if (made) CHECK(made->size() == e->result_size);
        }
    }
    // Hand-made files: a copy past the base, ops that make too little, an empty op, a long path, a control character.
    const auto make = [&](const std::string& path, std::uint32_t resultSize, const std::vector<std::vector<std::uint8_t>>& ops) {
        Bytes f{'R', 'M', 'E', 'D', 1, static_cast<std::uint8_t>(path.size())};
        f.insert(f.end(), path.begin(), path.end());
        const auto put = [&f](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) f.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
        };
        put(me::kTypeMotionList);
        put(static_cast<std::uint32_t>(base.size()));
        const me::Digest d = me::Sha256(base);
        f.insert(f.end(), d.begin(), d.end());
        put(resultSize);
        f.insert(f.end(), d.begin(), d.end());
        f.push_back(static_cast<std::uint8_t>(ops.size()));
        for (const auto& op : ops) f.insert(f.end(), op.begin(), op.end());
        return f;
    };
    const auto size = static_cast<std::uint32_t>(base.size());
    // One copy of the whole base, written as varints: 0, size, 0.
    const auto var = [](std::uint32_t v) {
        Bytes out;
        do {
            std::uint8_t b = static_cast<std::uint8_t>(v & 0x7F);
            v >>= 7;
            if (v != 0) b |= 0x80;
            out.push_back(b);
        } while (v != 0);
        return out;
    };
    auto copyOp = [&](std::uint32_t n, std::uint32_t at) {
        Bytes op{0};
        const Bytes a = var(n), b = var(at);
        op.insert(op.end(), a.begin(), a.end());
        op.insert(op.end(), b.begin(), b.end());
        return op;
    };
    const auto whole = me::Read(make(kAction, size, {copyOp(size, 0)}), &why);
    INFO(why);
    REQUIRE(whole.has_value());
    CHECK(me::Apply(*whole, base) == base);
    CHECK_FALSE(me::Read(make(kAction, size, {copyOp(size, 1)}), &why).has_value());   // one byte past the base
    CHECK(why.find("runs past") != std::string::npos);
    CHECK_FALSE(me::Read(make(kAction, size, {copyOp(size - 1, 0)}), &why).has_value());  // a byte short
    CHECK(why.find("whole list") != std::string::npos);
    CHECK_FALSE(me::Read(make(kAction, size, {copyOp(0, 0), copyOp(size, 0)}), &why).has_value());  // an empty op
    CHECK_FALSE(me::Read(make(std::string(64, 'a'), size, {copyOp(size, 0)}), &why).has_value());   // a path past 63
    CHECK_FALSE(me::Read(make("pawn\\pl\npl00", size, {copyOp(size, 0)}), &why).has_value());       // a line break in it
    CHECK(why.find("character") != std::string::npos);
    CHECK_FALSE(me::Read(make(kAction, 0x01000000u, {copyOp(size, 0)}), &why).has_value());          // past 16 MB
    // Ops no edit is made of: a copy of a few bytes, two adds in a row, more ops than the file or the list can hold (a file of a
    // few bytes that would have the game set aside room for millions).
    CHECK_FALSE(me::Read(make(kAction, size, {copyOp(8, 0), copyOp(size - 8, 8)}), &why).has_value());
    CHECK(why.find("fewer bytes") != std::string::npos);
    const auto addOp = [](std::uint8_t n) {
        Bytes op{1, n};
        for (std::uint8_t i = 0; i < n; ++i) op.push_back(static_cast<std::uint8_t>(0x30 + i));
        return op;
    };
    CHECK_FALSE(me::Read(make(kAction, size, {addOp(4), addOp(4), copyOp(size - 8, 8)}), &why).has_value());
    CHECK(why.find("adds after an add") != std::string::npos);
    const auto split = me::Read(make(kAction, size, {addOp(4), copyOp(size - 8, 4), addOp(4)}), &why);
    INFO(why);
    CHECK(split.has_value());  // an add, a copy, an add: how Make writes a change at each end
    const auto withCount = [&](std::uint32_t count) {
        Bytes f = make(kAction, size, {});
        f.pop_back();
        const Bytes c = var(count);
        f.insert(f.end(), c.begin(), c.end());
        const Bytes op = copyOp(size, 0);
        f.insert(f.end(), op.begin(), op.end());
        return f;
    };
    CHECK_FALSE(me::Read(withCount(0x00FFFFFFu), &why).has_value());
    CHECK(why.find("op count") != std::string::npos);
    CHECK_FALSE(me::Read(withCount(2), &why).has_value());  // one op more than the file holds
    CHECK(me::Read(withCount(1)).has_value());
}

TEST_CASE("motion edits: an edit made from another list is mostly bytes of its own", "[motion-edits]") {
    const Bytes base = List(7, {86, 110, 131, 90});
    Bytes swapped = base;
    Swap(swapped, 10, 18);
    CHECK_FALSE(me::MostlyNew(me::Make(kAction, base, swapped)));
    // Another list of the same name (a costume mod's own, another character's): its bytes match little of the game's.
    const Bytes other = List(99, {40, 41, 42, 43, 44, 45, 46, 47});
    const me::Edit e = me::Make(kAction, base, other);
    CHECK(me::MostlyNew(e));
    CHECK(me::Apply(e, base) == other);  // still exact: it is refused for what it carries, not for being wrong
    // Every op Make writes reads back (copies of 16 bytes or more, never two adds in a row).
    std::string why;
    const auto back = me::Read(me::Write(e), &why);
    INFO(why);
    CHECK(back.has_value());
}

TEST_CASE("motion edits: which list a file names, by its name", "[motion-edits]") {
    const std::vector<std::string> leaves = {"pl00action", "pl00", "pl00damage", "face", "pl00action2"};
    CHECK(me::LeafForFile("pl00action.lmt", leaves) == "pl00action");
    CHECK(me::LeafForFile("PL00ACTION.LMT", leaves) == "pl00action");
    CHECK(me::LeafForFile("pl00action_events.lmt", leaves) == "pl00action");  // the Workbench's attack save
    CHECK(me::LeafForFile("pl00action (1).lmt", leaves) == "pl00action");
    CHECK(me::LeafForFile("pl00action-trim.lmt", leaves) == "pl00action");
    CHECK(me::LeafForFile("pl00action2.lmt", leaves) == "pl00action2");       // the longest that fits
    CHECK(me::LeafForFile("pl00_test.lmt", leaves) == "pl00");
    CHECK(me::LeafForFile("pl00actionx.lmt", leaves).empty());                 // no separator after it
    CHECK(me::LeafForFile("my melee.lmt", leaves).empty());
    CHECK(me::LeafForFile("face.lmt", leaves) == "face");
}

TEST_CASE("motion edits: one edit a list and copy, the player's own first", "[motion-edits]") {
    const Bytes bsaa = List(6, {86, 110});
    const Bytes warrior = List(7, {86, 110, 70});
    Bytes e1 = bsaa, e2 = bsaa, e3 = warrior;
    Swap(e1, 10, 11);
    e2.back() ^= 1;
    Swap(e3, 10, 12);
    me::Edit mine = me::Make(kAction, bsaa, e1);
    mine.name = "Chris swap";
    mine.from = "yours";
    me::Edit shipped = me::Make("PAWN\\PL\\PL00\\MOTION\\PL00ACTION", bsaa, e2);
    shipped.name = "Mod's tweak";
    shipped.from = "the mod's";
    me::Edit warriorEdit = me::Make(kAction, warrior, e3);
    warriorEdit.name = "Warrior swap";
    warriorEdit.from = "yours";
    std::vector<std::string> log;
    const auto chosen = me::Choose({mine, warriorEdit, shipped}, &log);
    REQUIRE(chosen.size() == 2);
    CHECK(chosen[0].name == "Chris swap");
    CHECK(chosen[1].name == "Warrior swap");  // the same path, another copy: both
    REQUIRE(log.size() == 1);
    CHECK(log[0].find("\"Mod's tweak\" (the mod's) left out: \"Chris swap\" (yours)") == 0);
    CHECK(me::Key({}).empty());
    const std::string key = me::Key(chosen);
    CHECK(key.find("pawn\\pl\\pl00\\motion\\pl00action:") == 0);
    CHECK(key != me::Key({mine}));
    CHECK(me::Key({mine}) != me::Key({shipped}));  // another result: another key (the moves are built again)
}

TEST_CASE("motion edits: the edited list is the player's own, with another player or alone", "[motion-edits]") {
    const std::string damage = "pawn\\pl\\pl00\\motion\\pl00damage";
    const Bytes bsaaList = List(8, {86, 85, 131, 100, 201, 155, 176, 81, 110});
    const Bytes warriorList = List(9, {86, 85, 131, 100, 201, 155, 176, 81, 110, 70});
    Bytes swapped = bsaaList;
    Swap(swapped, 10, 18);
    me::Edit edit = me::Make(kAction, bsaaList, swapped);
    edit.name = "Chris Hook-Straight swap";
    const std::vector<me::Edit> edits = {edit};
    // Chris BSAA's archive (uPl00ChrisNormal.arc): the list the edit was made from, and his damage list.
    const Bytes bsaa = fx::WriteArchive({
        {"PAWN\\PL\\PL00\\MOTION\\PL00ACTION", looks::kTypeMotionList, bsaaList},
        {damage, looks::kTypeMotionList, Bytes(90, 3)},
    });
    const Bytes warrior = fx::WriteArchive({{kAction, looks::kTypeMotionList, warriorList}, {damage, looks::kTypeMotionList, Bytes(90, 3)}});
    REQUIRE_FALSE(bsaa.empty());
    // Alone (no other player): the edited list is copied all the same.
    std::vector<std::string> log;
    const auto alone = looks::BuildMovesArchive(bsaa, {}, "chris_bsaa", &log, &edits);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(alone.has_value());
    const std::string folder = looks::MovesFolder("chris_bsaa");
    REQUIRE(alone->lists.size() == 1);
    CHECK(alone->lists[0] == std::make_pair(std::string("PAWN\\PL\\PL00\\MOTION\\PL00ACTION"), folder + "\\PL00ACTION"));
    CHECK(fx::ReadArchiveEntry(alone->archive, folder + "\\PL00ACTION", looks::kTypeMotionList) == swapped);
    REQUIRE(alone->edited.size() == 1);
    CHECK(alone->edited.at(folder + "\\PL00ACTION") == "Chris Hook-Straight swap");
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("(your edit \"Chris Hook-Straight swap\")") != std::string::npos; }));
    // Beside Chris Warrior (another copy of the path): BSAA's edited, Warrior's own as before and not edited (a line says why).
    const auto beside = looks::BuildMovesArchive(bsaa, {warrior}, "chris_bsaa", nullptr, &edits);
    REQUIRE(beside.has_value());
    REQUIRE(beside->lists.size() == 1);
    CHECK(fx::ReadArchiveEntry(beside->archive, folder + "\\PL00ACTION", looks::kTypeMotionList) == swapped);
    log.clear();
    const auto theirs = looks::BuildMovesArchive(warrior, {bsaa}, "chris_warrior", &log, &edits);
    REQUIRE(theirs.has_value());
    REQUIRE(theirs->lists.size() == 1);
    CHECK(fx::ReadArchiveEntry(theirs->archive, looks::MovesFolder("chris_warrior") + "\\pl00action", looks::kTypeMotionList) == warriorList);
    CHECK(theirs->edited.empty());
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("another copy") != std::string::npos; }));
    // Warrior alone: nothing of its own (no edit fits, no other player).
    CHECK(looks::BuildMovesArchive(warrior, {}, "chris_warrior", nullptr, &edits)->lists.empty());
    // Two players in BSAA: each their own edited copy.
    const auto two = looks::BuildMovesArchive(bsaa, {bsaa}, "chris_bsaa", nullptr, &edits);
    REQUIRE(two.has_value());
    REQUIRE(two->lists.size() == 1);
    CHECK(fx::ReadArchiveEntry(two->archive, folder + "\\PL00ACTION", looks::kTypeMotionList) == swapped);
    // Without edits, as before the loader: BSAA alone has nothing of its own.
    CHECK(looks::BuildMovesArchive(bsaa, {}, "chris_bsaa", nullptr)->lists.empty());
}
