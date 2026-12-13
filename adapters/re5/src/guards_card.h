#pragma once

// The Executioner's Promise (configs/stops.json "executioner"; the Next Improvements workshop, 2026-12-10: "An Executioner who
// can't be hurt while one of his men stands", drawn with "Men left 7" and "Executioner, can't be hurt" on the HUD; decided "Take
// the bet: kill his 12 men, then he falls to one hit; 9,000 Naira + an epic pick"). The run counts his men
// (rm::RunController::ChampionGuardsLeft); this is what the player sees of it on the arena's card (the contract card's place,
// hud_modules.inc DrawContractCard) and the health he falls to. No engine or drawing here.

#include <algorithm>
#include <cstdint>
#include <string>

#include "contract_card.h"

namespace rmre5::guards {

// His health once his last man is down: one hit of anything. 2, not 1: the mod counts a boss dead at 1 (mod.cpp
// DetectEnemyDeaths), so at 1 he would fall untouched; any hit takes at least 1, and the game's own death comes at 0.
constexpr int kOneHitHealth = 2;

// What the card shows besides his men: the fight's prize (its stop choice's fight_win).
struct Terms {
    std::int64_t naira = 0;
    std::string reward;  // the pick's rarity ("epic")
};

// The arena's card: THE PROMISE and the prize; MEN LEFT and a bar of the men down while one stands ("HE CANT BE HURT"),
// then ONE HIT LEFT, met (it flashes green as it turns). `left` the men still standing or to come, `total` his men in all.
inline contract::Card Live(const Terms& t, int left, int total) {
    contract::Card c;
    c.head = "THE PROMISE";
    contract::Terms pay;
    pay.naira = t.naira;
    pay.reward = t.reward;
    c.pay = contract::Pay(pay);
    total = std::max(0, total);
    left = std::clamp(left, 0, total);
    if (left > 0) {
        c.goal = "MEN LEFT " + std::to_string(left);
        c.status = "HE CANT BE HURT";
        c.target = total;
        c.progress = total - left;
        c.state = contract::State::Open;
    } else {
        c.goal = "ONE HIT LEFT";
        c.status = "HIS MEN ARE DOWN";
        c.state = contract::State::Met;
    }
    return c;
}

// The health to set once his men are down: kOneHitHealth, or nothing when he is already at or under it.
inline int FallTo(int hp) { return hp > kOneHitHealth ? kOneHitHealth : hp; }

}  // namespace rmre5::guards
