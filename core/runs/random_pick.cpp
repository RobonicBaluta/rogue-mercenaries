// RANDOM's draw (rm/random_pick.h).
#include "rm/random_pick.h"

#include <algorithm>

namespace rm::randompick {

namespace {

std::vector<Candidate> PoolOf(const std::vector<CharacterAvailability>& characters, const StringSet* left_out,
                              const std::function<bool(const SkinAvailability&)>& blocked, const StringSet& skip) {
    std::vector<Candidate> out;
    for (std::size_t i = 0; i < characters.size(); ++i) {
        const CharacterAvailability& c = characters[i];
        if (c.gate != CharacterGate::Selectable || skip.count(c.id) != 0) continue;
        if (left_out != nullptr && left_out->count(c.id) != 0) continue;
        Candidate cand;
        cand.character = c.id;
        cand.index = i;
        for (const SkinAvailability& s : c.skins) {
            if (s.gate != CharacterGate::Selectable) continue;
            if (blocked && blocked(s)) continue;
            cand.skins.push_back(s.id);
        }
        if (!cand.skins.empty()) out.push_back(std::move(cand));
    }
    return out;
}

}  // namespace

std::vector<Candidate> Pool(const std::vector<CharacterAvailability>& characters, const StringSet& left_out,
                            const std::function<bool(const SkinAvailability&)>& blocked, const StringSet& skip) {
    std::vector<Candidate> out = PoolOf(characters, &left_out, blocked, skip);
    if (out.empty() && !left_out.empty()) out = PoolOf(characters, nullptr, blocked, skip);
    return out;
}

std::optional<Draw> DrawOne(const std::vector<Candidate>& pool, std::string_view last, Rng& rng) {
    if (pool.empty()) return std::nullopt;
    std::vector<const Candidate*> open;
    for (const Candidate& c : pool)
        if (c.character != last) open.push_back(&c);
    if (open.empty()) open.push_back(&pool.front());  // only the last one is there: it again
    const Candidate& who = *open[rng.Index(open.size())];
    Draw d;
    d.character = who.character;
    d.index = who.index;
    d.skin = who.skins[rng.Index(who.skins.size())];
    return d;
}

std::vector<std::size_t> Reel(const std::vector<Candidate>& pool, const Draw& drawn, std::size_t min_faces, Rng& rng) {
    std::vector<std::size_t> faces;
    if (pool.empty()) return {drawn.index};
    std::vector<std::size_t> round;
    for (const Candidate& c : pool) round.push_back(c.index);
    // Rounds of the whole pool, each shuffled, until there are enough; then the drawn one, never twice in a row.
    while (faces.size() + 1 < min_faces || faces.empty()) {
        rng.Shuffle(round);
        faces.insert(faces.end(), round.begin(), round.end());
        if (pool.size() == 1) break;
    }
    if (pool.size() > 1) {
        while (!faces.empty() && faces.back() == drawn.index) faces.pop_back();
    } else {
        faces.clear();
    }
    faces.push_back(drawn.index);
    return faces;
}

bool MayLeaveOut(const std::vector<CharacterAvailability>& characters, const StringSet& left_out, std::string_view character,
                 const StringSet& skip) {
    if (left_out.count(std::string(character)) != 0) return true;  // already out: nothing to check
    StringSet more = left_out;
    more.insert(std::string(character));
    return !PoolOf(characters, &more, {}, skip).empty();
}

}  // namespace rm::randompick

namespace rm {

StringSet randompick::Skipped(const Content& content) {
    StringSet out;
    for (const CharacterDef& c : content.characters())
        if (c.tester_only || !c.enabled) out.insert(c.id);
    return out;
}

bool RunController::SetRandomLeftOut(std::string_view character_id, bool out) {
    if (content_->FindCharacter(character_id) == nullptr) return false;
    const std::string id(character_id);
    const bool now = profile_.random_left_out.count(id) != 0;
    if (now == out) return true;
    if (out && !randompick::MayLeaveOut(Characters(), profile_.random_left_out, id, randompick::Skipped(*content_))) return false;
    if (out) profile_.random_left_out.insert(id);
    else profile_.random_left_out.erase(id);
    (void)SaveProfile("random_left_out");
    return true;
}

}  // namespace rm
