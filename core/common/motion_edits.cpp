#include "rm/motion_edits.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>
#include <utility>

namespace rm::motionedit {
namespace {

// ---- SHA-256 (FIPS 180-4) ----
constexpr std::uint32_t kRound[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline std::uint32_t Rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void Block(std::uint32_t state[8], const std::uint8_t* p) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(p[4 * i]) << 24) | (static_cast<std::uint32_t>(p[4 * i + 1]) << 16) |
               (static_cast<std::uint32_t>(p[4 * i + 2]) << 8) | static_cast<std::uint32_t>(p[4 * i + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t t1 = h + (Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25)) + ((e & f) ^ (~e & g)) + kRound[i] + w[i];
        const std::uint32_t t2 = (Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

std::string LowerText(std::string_view text) {
    std::string out(text);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::uint32_t Get32(const Bytes& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) | (static_cast<std::uint32_t>(b[at + 2]) << 16) |
           (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

// ---- the file ----
void Put32(Bytes& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
}
void PutVar(Bytes& out, std::uint64_t v) {
    do {
        std::uint8_t b = static_cast<std::uint8_t>(v & 0x7F);
        v >>= 7;
        if (v != 0) b |= 0x80;
        out.push_back(b);
    } while (v != 0);
}

struct Reader {
    const Bytes& b;
    std::size_t at = 0;
    bool ok = true;
    bool Need(std::size_t n) {
        if (!ok || n > b.size() - at) ok = false;
        return ok;
    }
    std::uint8_t U8() { return Need(1) ? b[at++] : 0; }
    std::uint32_t U32() {
        if (!Need(4)) return 0;
        const std::uint32_t v = Get32(b, at);
        at += 4;
        return v;
    }
    std::uint64_t Var() {
        std::uint64_t v = 0;
        for (int shift = 0; shift < 35; shift += 7) {  // five bytes hold every size this reads
            const std::uint8_t byte = U8();
            if (!ok) return 0;
            v |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) return v;
        }
        ok = false;
        return 0;
    }
};

// ---- the differ ----
constexpr std::size_t kWindow = 8;    // the bytes the index hashes
constexpr int kChainDepth = 64;       // the base positions tried at a byte

inline std::uint64_t Load8(const std::uint8_t* p) {
    std::uint64_t v = 0;
    std::memcpy(&v, p, 8);
    return v;
}

std::size_t MatchLength(const Bytes& base, std::size_t b, const Bytes& edited, std::size_t t) {
    const std::size_t most = std::min(base.size() - b, edited.size() - t);
    std::size_t n = 0;
    while (n < most && base[b + n] == edited[t + n]) ++n;
    return n;
}

}  // namespace

Digest Sha256(const std::uint8_t* data, std::size_t size) {
    std::uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::size_t at = 0;
    for (; size - at >= 64; at += 64) Block(state, data + at);
    std::uint8_t tail[128] = {};
    const std::size_t left = size - at;
    if (left > 0) std::memcpy(tail, data + at, left);
    tail[left] = 0x80;
    const std::size_t blocks = left + 1 + 8 <= 64 ? 1 : 2;
    const std::uint64_t bits = static_cast<std::uint64_t>(size) * 8;
    for (int i = 0; i < 8; ++i) tail[blocks * 64 - 1 - i] = static_cast<std::uint8_t>((bits >> (8 * i)) & 0xFF);
    for (std::size_t i = 0; i < blocks; ++i) Block(state, tail + i * 64);
    Digest out{};
    for (int i = 0; i < 8; ++i) {
        out[4 * i] = static_cast<std::uint8_t>(state[i] >> 24);
        out[4 * i + 1] = static_cast<std::uint8_t>(state[i] >> 16);
        out[4 * i + 2] = static_cast<std::uint8_t>(state[i] >> 8);
        out[4 * i + 3] = static_cast<std::uint8_t>(state[i]);
    }
    return out;
}

std::string Hex(const Digest& digest, std::size_t chars) {
    static const char* const kHex = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t b : digest) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 15]);
    }
    if (chars < out.size()) out.resize(chars);
    return out;
}

Edit Make(std::string_view list_path, const Bytes& base, const Bytes& edited) {
    Edit edit;
    edit.list_path = std::string(list_path);
    edit.base_size = static_cast<std::uint32_t>(base.size());
    edit.base = Sha256(base);
    edit.result_size = static_cast<std::uint32_t>(edited.size());
    edit.result = Sha256(edited);
    // An index of the base: every position by a hash of its next 8 bytes, chained newest first (zlib's head and prev).
    int bits = 10;
    while (bits < 22 && (std::size_t{1} << bits) < base.size()) ++bits;
    std::vector<std::int32_t> head(std::size_t{1} << bits, -1);
    std::vector<std::int32_t> prev(base.size() >= kWindow ? base.size() - kWindow + 1 : 0, -1);
    const auto hash = [bits](const std::uint8_t* p) {
        return static_cast<std::size_t>((Load8(p) * 0x9E3779B97F4A7C15ull) >> (64 - bits));
    };
    for (std::size_t i = 0; i < prev.size(); ++i) {
        const std::size_t h = hash(base.data() + i);
        prev[i] = head[h];
        head[h] = static_cast<std::int32_t>(i);
    }
    Bytes pending;  // added bytes not yet put in an op
    const auto flush = [&]() {
        if (pending.empty()) return;
        Op op;
        op.copy = false;
        op.at = static_cast<std::uint32_t>(edit.added.size());
        op.size = static_cast<std::uint32_t>(pending.size());
        edit.added.insert(edit.added.end(), pending.begin(), pending.end());
        edit.ops.push_back(op);
        pending.clear();
    };
    bool haveDelta = false;
    std::int64_t delta = 0;  // the last copy's base offset minus its place in the edited list
    std::size_t t = 0;
    while (t < edited.size()) {
        std::size_t bestLen = 0, bestAt = 0;
        // Where the last copy would go on (a change in place: the rest lines up again), then the index.
        if (haveDelta) {
            const std::int64_t b = static_cast<std::int64_t>(t) + delta;
            if (b >= 0 && static_cast<std::size_t>(b) < base.size()) {
                bestLen = MatchLength(base, static_cast<std::size_t>(b), edited, t);
                bestAt = static_cast<std::size_t>(b);
            }
        }
        if (bestLen < kMinCopy && t + kWindow <= edited.size() && !prev.empty()) {
            std::int32_t c = head[hash(edited.data() + t)];
            for (int depth = 0; c >= 0 && depth < kChainDepth; ++depth, c = prev[static_cast<std::size_t>(c)]) {
                const std::size_t len = MatchLength(base, static_cast<std::size_t>(c), edited, t);
                if (len > bestLen) {
                    bestLen = len;
                    bestAt = static_cast<std::size_t>(c);
                    if (len >= 4096) break;
                }
            }
        }
        if (bestLen < kMinCopy) {
            pending.push_back(edited[t]);
            ++t;
            continue;
        }
        // Back over the bytes added just before while they match too.
        while (!pending.empty() && bestAt > 0 && base[bestAt - 1] == edited[t - 1]) {
            pending.pop_back();
            --bestAt;
            --t;
            ++bestLen;
        }
        flush();
        Op op;
        op.copy = true;
        op.at = static_cast<std::uint32_t>(bestAt);
        op.size = static_cast<std::uint32_t>(bestLen);
        edit.ops.push_back(std::move(op));
        delta = static_cast<std::int64_t>(bestAt) - static_cast<std::int64_t>(t);
        haveDelta = true;
        t += bestLen;
    }
    flush();
    return edit;
}

std::size_t AddedBytes(const Edit& edit) {
    std::size_t n = 0;
    for (const Op& op : edit.ops) {
        if (!op.copy) n += op.size;
    }
    return n;
}

bool MostlyNew(const Edit& edit) { return AddedBytes(edit) * 2 > edit.result_size; }

bool Fits(const Edit& edit, const Bytes& list) { return list.size() == edit.base_size && Sha256(list) == edit.base; }

std::optional<Bytes> Apply(const Edit& edit, const Bytes& base, std::string* why) {
    const auto fail = [why](std::string text) -> std::optional<Bytes> {
        if (why) *why = std::move(text);
        return std::nullopt;
    };
    if (!Fits(edit, base)) return fail("made from another copy of " + edit.list_path);
    if (edit.result_size > kMaxListSize) return fail("the list it makes is too large");
    Bytes out;
    out.reserve(edit.result_size);
    for (const Op& op : edit.ops) {
        if (op.copy) {
            if (op.at > base.size() || op.size > base.size() - op.at) return fail("an op runs past the game's list");
            if (op.size > edit.result_size - out.size()) return fail("the ops make more than the list");
            out.insert(out.end(), base.begin() + op.at, base.begin() + op.at + op.size);
        } else {
            if (op.at > edit.added.size() || op.size > edit.added.size() - op.at) return fail("an op runs past its own bytes");
            if (op.size > edit.result_size - out.size()) return fail("the ops make more than the list");
            out.insert(out.end(), edit.added.begin() + op.at, edit.added.begin() + op.at + op.size);
        }
    }
    if (out.size() != edit.result_size || Sha256(out) != edit.result) return fail("the list made is not the one the edit names");
    return out;
}

Bytes Write(const Edit& edit) {
    Bytes out{'R', 'M', 'E', 'D', kFormatVersion};
    PutVar(out, edit.list_path.size());
    out.insert(out.end(), edit.list_path.begin(), edit.list_path.end());
    Put32(out, edit.type);
    Put32(out, edit.base_size);
    out.insert(out.end(), edit.base.begin(), edit.base.end());
    Put32(out, edit.result_size);
    out.insert(out.end(), edit.result.begin(), edit.result.end());
    PutVar(out, edit.ops.size());
    for (const Op& op : edit.ops) {
        out.push_back(op.copy ? 0 : 1);
        if (op.copy) {
            PutVar(out, op.size);
            PutVar(out, op.at);
        } else {
            PutVar(out, op.size);
            out.insert(out.end(), edit.added.begin() + op.at, edit.added.begin() + op.at + op.size);
        }
    }
    return out;
}

std::optional<Edit> Read(const Bytes& file, std::string* why) {
    const auto fail = [why](std::string text) -> std::optional<Edit> {
        if (why) *why = std::move(text);
        return std::nullopt;
    };
    if (file.size() < 5 || std::memcmp(file.data(), "RMED", 4) != 0) return fail("not an edit file (no RMED at its start)");
    if (file[4] != kFormatVersion) return fail("an edit file of version " + std::to_string(file[4]) + " (this reads 1)");
    Reader r{file, 5};
    Edit edit;
    const std::uint64_t pathSize = r.Var();
    if (!r.ok || pathSize == 0 || pathSize > kMaxPathSize || !r.Need(static_cast<std::size_t>(pathSize))) return fail("its list path cannot be read");
    edit.list_path.assign(reinterpret_cast<const char*>(file.data() + r.at), static_cast<std::size_t>(pathSize));
    r.at += static_cast<std::size_t>(pathSize);
    for (const char ch : edit.list_path) {
        if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) >= 0x7F) return fail("its list path holds a character no path has");
    }
    edit.type = r.U32();
    edit.base_size = r.U32();
    if (r.Need(32)) {
        std::memcpy(edit.base.data(), file.data() + r.at, 32);
        r.at += 32;
    }
    edit.result_size = r.U32();
    if (r.Need(32)) {
        std::memcpy(edit.result.data(), file.data() + r.at, 32);
        r.at += 32;
    }
    if (!r.ok) return fail("it ends early");
    if (edit.type != kTypeMotionList) return fail("it is not for a motion list");
    if (edit.base_size > kMaxListSize || edit.result_size > kMaxListSize) return fail("it names a list too large for an archive");
    const std::uint64_t count = r.Var();
    // Each op is 3 bytes of the file at least, and Make never writes more than a copy of kMinCopy bytes and an add a pair.
    if (!r.ok || count > (file.size() - r.at) / 3 || count > 2 * (std::uint64_t{edit.result_size} / kMinCopy) + 1) return fail("its op count cannot be");
    edit.ops.reserve(static_cast<std::size_t>(count));
    std::uint64_t made = 0;
    bool lastAdd = false;
    for (std::uint64_t i = 0; i < count; ++i) {
        Op op;
        const std::uint8_t kind = r.U8();
        const std::uint64_t size = r.Var();
        if (!r.ok || kind > 1 || size == 0 || size > edit.result_size - made) return fail("op " + std::to_string(i + 1) + " cannot be");
        op.copy = kind == 0;
        op.size = static_cast<std::uint32_t>(size);
        if (op.copy) {
            const std::uint64_t at = r.Var();
            if (!r.ok || at > edit.base_size || size > edit.base_size - at) return fail("op " + std::to_string(i + 1) + " runs past the game's list");
            if (size < kMinCopy) return fail("op " + std::to_string(i + 1) + " copies fewer bytes than an edit does");
            op.at = static_cast<std::uint32_t>(at);
            lastAdd = false;
        } else {
            if (lastAdd) return fail("op " + std::to_string(i + 1) + " adds after an add");
            if (!r.Need(static_cast<std::size_t>(size))) return fail("it ends early");
            op.at = static_cast<std::uint32_t>(edit.added.size());
            edit.added.insert(edit.added.end(), file.begin() + static_cast<std::ptrdiff_t>(r.at), file.begin() + static_cast<std::ptrdiff_t>(r.at + size));
            r.at += static_cast<std::size_t>(size);
            lastAdd = true;
        }
        made += size;
        edit.ops.push_back(op);
    }
    if (made != edit.result_size) return fail("its ops do not make the whole list");
    if (r.at != file.size()) return fail("it has bytes after its last op");
    return edit;
}

bool IsMotionList(const Bytes& data) { return data.size() >= 8 && std::memcmp(data.data(), "LMT\0", 4) == 0; }

std::vector<SlotChange> SlotChanges(const Bytes& before, const Bytes& after) {
    std::vector<SlotChange> out;
    if (!IsMotionList(before) || !IsMotionList(after)) return out;
    const auto count = [](const Bytes& b) {
        const std::size_t n = static_cast<std::size_t>(b[6] | (b[7] << 8));
        return 8 + 4 * n <= b.size() ? n : (b.size() - 8) / 4;
    };
    const auto slot = [](const Bytes& b, std::size_t n, std::size_t i, std::uint32_t& frames) {
        frames = 0;
        if (i >= n) return std::uint32_t{0};
        const std::uint32_t p = Get32(b, 8 + 4 * i);
        if (p != 0 && b.size() >= 12 && p <= b.size() - 12) frames = Get32(b, p + 8);
        return p;
    };
    const std::size_t nb = count(before), na = count(after);
    for (std::size_t i = 0; i < std::max(nb, na); ++i) {
        SlotChange c;
        c.slot = static_cast<int>(i);
        const std::uint32_t pb = slot(before, nb, i, c.frames_before);
        const std::uint32_t pa = slot(after, na, i, c.frames_after);
        c.moved = pb != pa;
        if (c.moved || c.frames_before != c.frames_after) out.push_back(c);
    }
    return out;
}

std::string DescribeSlots(const std::vector<SlotChange>& changes) {
    if (changes.empty()) return "no slot points elsewhere or changed length";
    std::string out = changes.size() == 1 ? "raw slot " : "raw slots ";
    const std::size_t shown = std::min<std::size_t>(changes.size(), 12);
    for (std::size_t i = 0; i < shown; ++i) {
        const SlotChange& c = changes[i];
        if (i > 0) out += ", ";
        out += std::to_string(c.slot) + " (";
        if (c.frames_before == 0 && c.frames_after == 0) out += "empty";
        else if (c.frames_before == c.frames_after) out += std::to_string(c.frames_after) + " frames, its motion moved";
        else out += std::to_string(c.frames_before) + " -> " + std::to_string(c.frames_after) + " frames";
        out += ")";
    }
    if (changes.size() > shown) out += " and " + std::to_string(changes.size() - shown) + " more";
    return out;
}

std::string LeafForFile(std::string_view file_name, const std::vector<std::string>& leaves) {
    std::string stem = LowerText(file_name);
    if (const std::size_t dot = stem.rfind('.'); dot != std::string::npos && dot > 0) stem.resize(dot);
    std::string best;
    for (const std::string& leaf : leaves) {
        const std::string want = LowerText(leaf);
        if (want.empty() || want.size() > stem.size() || stem.compare(0, want.size(), want) != 0) continue;
        if (want.size() < stem.size() && std::string_view("_- .(").find(stem[want.size()]) == std::string_view::npos) continue;
        if (want.size() > best.size()) best = leaf;
    }
    return best;
}

std::vector<Edit> Choose(const std::vector<Edit>& edits, std::vector<std::string>* log) {
    std::vector<Edit> out;
    for (const Edit& e : edits) {
        const std::string path = LowerText(e.list_path);
        const auto kept = std::find_if(out.begin(), out.end(), [&](const Edit& k) { return k.base == e.base && LowerText(k.list_path) == path; });
        if (kept == out.end()) {
            out.push_back(e);
            continue;
        }
        if (log) {
            log->push_back("\"" + e.name + "\" (" + e.from + ") left out: \"" + kept->name + "\" (" + kept->from + ") edits the same copy of " +
                           e.list_path + "; one edit a list");
        }
    }
    return out;
}

std::string Key(const std::vector<Edit>& edits) {
    std::string out;
    for (const Edit& e : edits) {
        out += (out.empty() ? "" : ",") + LowerText(e.list_path) + ":" + Hex(e.base, 16) + ">" + Hex(e.result, 16);
    }
    return out;
}

}  // namespace rm::motionedit
