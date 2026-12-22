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

// An online arena's promise (2026-12-22, card E): the host's heartbeat counts his men only, so the prize comes from this PC's
// own stops (both PCs have the same file: the handshake's content hash), the online version of the choice that sets that many
// men. None found: no prize said.
inline Terms OnlineTerms(const rm::StopsConfig& stops, int total) {
    for (const rm::StopDef& def : stops.stops) {
        const rm::StopDef online = rm::OnlineVersion(def);
        for (const rm::StopChoice& choice : online.choices) {
            for (const rm::StopOutcome* outcome : {&choice.win, &choice.lose}) {
                if (outcome->next.fight == "champion" && outcome->next.guards == total)
                    return Terms{choice.fight_win.naira, choice.fight_win.reward};
            }
        }
    }
    return {};
}

// Online (2026-12-22, card E, "Online: the rest of the run"): the host's stuck rules as solo's RescueStuckEnemies. The count
// their quiet clock follows: his men left while one stands (they are adds outside the arena's count, the champion alone),
// else the arena's own.
inline int RescueCount(int men, int remaining) { return men > 0 ? men : remaining; }
// ... and whether this enemy is "the last one" a stuck rule pulls in and finishes: while his men stand the very last of them,
// never him; in any other champion fight none (he is its boss); else the arena's last enemy.
inline bool LastOne(int men, int remaining, bool championFight, bool isChampion) {
    if (men > 0) return men == 1 && !isChampion;
    return remaining == 1 && !championFight;
}

// The guest's side of his men (the host's heartbeat's stop block, its kGuards count): what changed since its last look.
// `left` his men left (-1: no such fight), `total` in all. Says once when the fight's men are first seen and once when the
// last is down (the toast solo shows on the host's PC), and each change in between for the log.
struct GuestMen {
    int left = -1, total = 0;
    bool fell = false;
    struct Seen {
        bool start = false, down = false, changed = false;
    };
    Seen Observe(int nowLeft, int nowTotal) {
        Seen s;
        if (nowLeft < 0 || nowTotal <= 0) {  // no fight with men (or its block gone): the next one starts over
            *this = {};
            return s;
        }
        if (left < 0 || nowTotal != total) {
            *this = {};
            total = nowTotal;
            s.start = nowLeft > 0;
            fell = nowLeft == 0;  // first seen with none left: nothing to say
        } else {
            s.changed = nowLeft != left;
        }
        left = nowLeft;
        if (left == 0 && !fell) s.down = fell = true;
        return s;
    }
    [[nodiscard]] bool Guarded() const { return left > 0; }
};

}  // namespace rmre5::guards
