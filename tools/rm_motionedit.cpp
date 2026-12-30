// Your animation edits outside the game, with the mod's own code (rm/motion_edits.h): what the game does with mods\Motions at
// start, to check an edit by hand or make one without starting the game. Reads archives and lists; writes only the file named.
//
//     rm_motionedit make <archive.arc> <list path> <edited.lmt> [<out.rmedit>]
//         the edit of <edited.lmt> against the archive's copy of <list path>: its added bytes and changed slots, checked by
//         putting it back on that copy; written to <out.rmedit> when given
//     rm_motionedit apply <archive.arc> <edit.rmedit> <out.lmt>
//         the edited list a player's game builds from their own archive and the edit (refused when their copy is another)
//     rm_motionedit show <edit.rmedit>
//         what the edit names: its list, the copy it was made from, the list it makes, its ops
//     rm_motionedit hook <archive.arc> <skin> <out.arc> [<edit.rmedit>]
//         build the same private Chris list as the adapter, for a local comparison on the original outfit
//
// Exit 0 when done, 1 when refused (why on stderr), 2 for bad arguments or unreadable files.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#include "rm/costume_looks.h"
#include "rm/chris_hook.h"
#include "rm/inflate.h"
#include "rm/motion_edits.h"

namespace me = rm::motionedit;
using me::Bytes;

namespace {

std::optional<Bytes> ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool WriteFile(const std::filesystem::path& path, const Bytes& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

// The archive's motion list at `path` (any case), inflated.
std::optional<Bytes> ListFrom(const Bytes& archive, const std::string& path) {
    for (const rm::looks::ListSpan& s : rm::looks::ListSpans(archive)) {
        if (Lower(s.path) != Lower(path) || s.at > archive.size() || s.packed > archive.size() - s.at) continue;
        Bytes out;
        if (rm::ZlibInflate(archive.data() + s.at, s.packed, out, s.size + 1) && out.size() == s.size) return out;
        return std::nullopt;
    }
    return std::nullopt;
}

void Describe(const me::Edit& e) {
    std::printf("list    %s\n", e.list_path.c_str());
    std::printf("from    %u bytes, SHA-256 %s\n", e.base_size, me::Hex(e.base).c_str());
    std::printf("makes   %u bytes, SHA-256 %s\n", e.result_size, me::Hex(e.result).c_str());
    std::size_t copies = 0, adds = 0;
    for (const me::Op& op : e.ops) (op.copy ? copies : adds)++;
    std::printf("ops     %zu copies of the game's bytes, %zu adds (%zu bytes of its own)\n", copies, adds, me::AddedBytes(e));
}

}  // namespace

int main(int argc, char** argv) {
    const std::string verb = argc > 1 ? argv[1] : "";
    if (verb == "hook" && (argc == 5 || argc == 6)) {
        const auto archive = ReadFile(argv[2]);
        if (!archive || !rm::chris_hook::Outfit(argv[3])) return 2;
        std::vector<me::Edit> edits;
        if (argc == 6) {
            const auto file = ReadFile(argv[5]);
            const auto edit = file ? me::Read(*file) : std::nullopt;
            if (!edit) return std::fputs("cannot read the edit\n", stderr), 2;
            edits.push_back(*edit);
            edits.back().name = "preview";
        }
        std::vector<std::string> log;
        const auto built = rm::looks::BuildMovesArchive(*archive, {}, argv[3], &log, &edits);
        for (const auto& line : log) std::puts(line.c_str());
        if (!built || (argc == 6 && built->edited.empty())) return 1;
        for (const auto& [from, to] : built->lists) {
            if (from == rm::chris_hook::kAction && (to.ends_with("_hook0a") || to.ends_with("_hook12")))
                return WriteFile(argv[4], built->archive) ? 0 : 2;
        }
        return 1;
    }
    if (verb == "show" && argc == 3) {
        const auto file = ReadFile(argv[2]);
        if (!file) return std::fputs("cannot read the edit\n", stderr), 2;
        std::string why;
        const auto edit = me::Read(*file, &why);
        if (!edit) return std::fprintf(stderr, "not read: %s\n", why.c_str()), 1;
        Describe(*edit);
        return 0;
    }
    if (verb == "make" && (argc == 5 || argc == 6)) {
        const auto archive = ReadFile(argv[2]);
        const auto edited = ReadFile(argv[4]);
        if (!archive || !edited) return std::fputs("cannot read the archive or the edited list\n", stderr), 2;
        const auto base = ListFrom(*archive, argv[3]);
        if (!base) return std::fprintf(stderr, "the archive holds no readable motion list at %s\n", argv[3]), 1;
        if (*base == *edited) return std::fputs("the edited list is the archive's own, unchanged: nothing to make\n", stderr), 1;
        const me::Edit edit = me::Make(argv[3], *base, *edited);
        if (me::MostlyNew(edit)) {
            return std::fprintf(stderr,
                                "%zu of its %zu bytes match nothing in the archive's %s: it was not made from this list (a costume mod's own, or "
                                "another list); the game leaves such an edit out\n",
                                me::AddedBytes(edit), edited->size(), argv[3]),
                   1;
        }
        std::string why;
        const auto again = me::Apply(edit, *base, &why);
        if (!again || *again != *edited) return std::fprintf(stderr, "the edit does not give the list back: %s\n", why.c_str()), 1;
        const Bytes file = me::Write(edit);
        Describe(edit);
        std::printf("slots   %s\n", me::DescribeSlots(me::SlotChanges(*base, *edited)).c_str());
        std::printf("file    %zu bytes\n", file.size());
        if (argc == 6 && !WriteFile(argv[5], file)) return std::fputs("cannot write the edit\n", stderr), 2;
        return 0;
    }
    if (verb == "apply" && argc == 5) {
        const auto archive = ReadFile(argv[2]);
        const auto file = ReadFile(argv[3]);
        if (!archive || !file) return std::fputs("cannot read the archive or the edit\n", stderr), 2;
        std::string why;
        const auto edit = me::Read(*file, &why);
        if (!edit) return std::fprintf(stderr, "the edit is not read: %s\n", why.c_str()), 1;
        const auto base = ListFrom(*archive, edit->list_path);
        if (!base) return std::fprintf(stderr, "the archive holds no readable motion list at %s\n", edit->list_path.c_str()), 1;
        const auto made = me::Apply(*edit, *base, &why);
        if (!made) return std::fprintf(stderr, "refused: %s\n", why.c_str()), 1;
        if (!WriteFile(argv[4], *made)) return std::fputs("cannot write the list\n", stderr), 2;
        std::printf("%zu bytes, SHA-256 %s\n", made->size(), me::Hex(me::Sha256(*made)).c_str());
        return 0;
    }
    std::fputs("usage: rm_motionedit make <archive.arc> <list path> <edited.lmt> [<out.rmedit>]\n"
               "       rm_motionedit apply <archive.arc> <edit.rmedit> <out.lmt>\n"
               "       rm_motionedit show <edit.rmedit>\n"
               "       rm_motionedit hook <archive.arc> <skin> <out.arc> [<edit.rmedit>]\n",
               stderr);
    return 2;
}
