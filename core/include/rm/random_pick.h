// RANDOM on CHARACTERS (desk random-character-and-skin; Men10doh_Mike's suggestion, the user's answers on the Random
// Character and Skin workshop, 2026-12-22, https://claude.ai/artifact/1rVjFVsEedRjFaRKX3TVgv): "A button to randomize your
// character and skin for those of us that can't decide". RANDOM is a pick like a character; the run's start draws who plays,
// kept hidden until then. Who is in the draw: every character this player can play, minus the ones left out with X (saved
// with the profile, Profile::random_left_out); each of them equally likely, never the same one twice in a row when another is
// there (Profile::random_last), then one of the outfits they own (its build too). The dice are the draw's own: no run's seed
// moves.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"
#include "rm/rng.h"
#include "rm/run_controller.h"

namespace rm::randompick {

/// A character the draw may land on, with the outfits it may wear.
struct Candidate {
    std::string character;
    std::size_t index = 0;           // its place in the list the pool was made from (CHARACTERS' order)
    std::vector<std::string> skins;  // its outfits the player owns, in CHARACTERS' order (never empty)
};

/// What a draw landed on.
struct Draw {
    std::string character;
    std::size_t index = 0;  // Candidate::index
    std::string skin;
};

/// The draw's pool from CHARACTERS as this profile sees them (RunController::Characters): each Selectable character not in
/// `left_out` nor `skip` (a tester's character), with its Selectable outfits but those `blocked` refuses (split screen: the
/// costume slot the other player wears; online: the partner's). When `left_out` would leave nobody, it is set aside: the
/// draw never comes up empty while someone can be played. Characters with no outfit left are not in it.
std::vector<Candidate> Pool(const std::vector<CharacterAvailability>& characters, const StringSet& left_out,
                            const std::function<bool(const SkinAvailability&)>& blocked = {}, const StringSet& skip = {});

/// One draw from `pool`: each character equally likely (not `last` when someone else is there), then one of its outfits.
/// Nothing when the pool is empty.
std::optional<Draw> DrawOne(const std::vector<Candidate>& pool, std::string_view last, Rng& rng);

/// The faces the reveal's reel rolls past before it rests on the drawn one (the workshop's "reel"): the pool's characters
/// (their Candidate::index), shuffled, as many rounds as make at least `min_faces`, the drawn one last and never right after
/// itself. `pool` must hold `drawn`.
std::vector<std::size_t> Reel(const std::vector<Candidate>& pool, const Draw& drawn, std::size_t min_faces, Rng& rng);

/// Whether X may take `character` out of the draw now: false for the last one left in it (RANDOM would draw nobody).
bool MayLeaveOut(const std::vector<CharacterAvailability>& characters, const StringSet& left_out, std::string_view character,
                 const StringSet& skip = {});

/// The characters never in the draw: a tester's own and the ones switched off (Pool's and MayLeaveOut's `skip`).
StringSet Skipped(const Content& content);

}  // namespace rm::randompick
