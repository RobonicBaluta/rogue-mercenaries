#pragma once
// The chest card (the QoL Ideas workshop, 2026-12-14; MrPatriot on Discord #suggestions 1578320266856108152: "When you unlock
// something with a key, you get a small pop-up with an image of the objects/money you got (It's hard to read the small text
// while you're trying to survive)"). The user's answers: a card at the top middle, where the line was (c-where top); the
// game's pictures with names and counts, the Naira as a gold sign, a gun's rarity border, the keys left (c-look names); for
// everything you get mid-fight: chests, KEY FOUND, a build's stat gains, supply crate rounds (c-what gains); quick picks: a
// sound with it, LOCKED as a card too. Later: the partner's chests.
// Each player's cards: the newest first, three at most, each shown kShow seconds and faded over kFade; the newest whole, the
// older ones a line each under it. Pure: hud_modules.inc draws them (DrawLootCards).
#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace rmre5::lootcard {

// Refill: a build's kill refill (Fourth Survivor, Scavenger, Shotgun Rush; BonesKel on Discord, 2026-12-14): one at a time,
// the newest takes the older's place, so refills that come every few kills never push a chest or a key away.
enum class Kind { Chest, Locked, Key, Stat, Crate, Refill };

// One thing on a card: a square with its picture, its name under it.
struct Part {
    std::uint32_t item = 0;   // the game's item picture (0: none)
    std::string named;        // a named gun's own picture first ("": none)
    std::string icon;         // the mod's icon when there is no picture ("key", "star"; "": none)
    bool naira = false;       // the Naira sign, gold, in the square
    std::string name;         // under the square: "HANDGUN AMMO", "₦1,400"
    std::string count;        // in the square's corner: "x30" ("": none)
    std::string tag;          // across the square's top: "RARE", "REFINED" ("": none)
    std::uint32_t argb = 0;   // the square's frame and its tag (0xAARRGGBB; 0: the plain frame)
    bool crossed = false;     // struck through (LOCKED's key)
};

struct Card {
    Kind kind = Kind::Chest;
    std::string title;        // "CHEST 3", "LOCKED", "KEY FOUND", "EXCELLA", "SUPPLY CRATE"
    std::string note;         // at the title's right: "KEY USED · 1 KEY LEFT", "KILL MAJINI FOR KEYS"
    std::vector<Part> parts;
    double at = 0.0;          // when it came
};

constexpr double kShow = 3.5, kFade = 0.5, kSlide = 0.18;
constexpr std::size_t kMost = 3;
constexpr float kLineHeight = 22.0f;  // an older card's line under the newest

// A player's cards, the newest first.
class Stack {
public:
    void Push(Card card) {
        if (card.kind == Kind::Refill) std::erase_if(cards_, [](const Card& c) { return c.kind == Kind::Refill; });
        cards_.push_front(std::move(card));
        while (cards_.size() > kMost) cards_.pop_back();
    }
    // Drops the cards that are over by `now` (and any from a clock that went back: a new match's).
    void Drop(double now) {
        std::erase_if(cards_, [&](const Card& c) { return now - c.at >= kShow + kFade || now < c.at - 1.0; });
    }
    [[nodiscard]] const std::deque<Card>& Cards() const { return cards_; }
    void Clear() { cards_.clear(); }

private:
    std::deque<Card> cards_;
};

// A card's opacity at `now`: whole while it shows, then fading over kFade.
inline float Alpha(const Card& c, double now) {
    const double age = now - c.at;
    if (age < 0.0) return 1.0f;
    if (age < kShow) return 1.0f;
    return static_cast<float>(std::clamp(1.0 - (age - kShow) / kFade, 0.0, 1.0));
}

// Its entrance, 0 as it comes to 1 kSlide later (it slides down into place).
inline float In(const Card& c, double now) { return static_cast<float>(std::clamp((now - c.at) / kSlide, 0.0, 1.0)); }

// "1 KEY LEFT", "NO KEYS LEFT", "3 KEYS LEFT".
inline std::string KeysLeft(int keys) {
    if (keys <= 0) return "NO KEYS LEFT";
    return std::to_string(keys) + (keys == 1 ? " KEY LEFT" : " KEYS LEFT");
}

// A chest card's note: "KEY USED · 1 KEY LEFT" when it took a key; a charm that made it hold a gun first ("FIDELITY CARD").
inline std::string ChestNote(bool keyUsed, int keysLeft, const std::string& charm) {
    std::string note = charm;
    if (keyUsed) note += (note.empty() ? "" : "   ") + std::string("KEY USED \xC2\xB7 ") + KeysLeft(keysLeft);
    return note;
}

// "x30" (nothing for one).
inline std::string Count(int n) { return n > 1 ? "x" + std::to_string(n) : std::string(); }

// A build's stat gain in words: "DAMAGE +5%".
inline std::string StatGain(const std::string& stat, double amount) {
    return stat + " +" + std::to_string(static_cast<int>(amount * 100.0 + (amount >= 0 ? 0.5 : -0.5))) + "%";
}

}  // namespace rmre5::lootcard
