# The unique beside its base gun

The Next Plan's first card (the user's round-3 pick on the Content Roadmap, card `own_models`: "a unique beside its base
gun"; on 2026-12-01 "start with the next in line"): carry the M92F and the Red9 together, each with its own model, its own
rounds and levels, its own picture. It also unblocks the user's own guns' drops ("always in the shop": p2.drops).

## What stands in the way today

- The core keeps one gun of each base (`RunController::GrantWeapon` replaces the run's gun of the same base), and the
  rewards never offer a named gun whose base the run holds.
- The adapter maps a grid record to the run's gun by its item (one item, one base, one instance), refuses a second record
  of a gun already held (`GiveItem`), and a named gun's look is its base gun's archive read from the mod for every copy of
  that gun (`UpdateModRedirects`), its picture painted on the base gun's cut (`gun_looks`).

## What the engine offers (static, research/re5-engine-map.md)

- Every carried gun's inventory record has its own weapon object at `+0x2C` ("Weapon models by path"), so two records of
  one gun could each wear a model: `engine::SetModel` puts a model on a unit (the Uroboros form's body does).
- A gun's model comes from its class's resource list by path (`pawn\wp\wp02\model\wp0200`); a mod's model loaded beside the
  game's needs a path of its own: a renamed copy of the mod's model entry (its path and the texture names it holds in fixed
  64-byte fields) in an archive the mod builds from the player's copy of the mod.
- The four empty gun records (0x0118, 0x0128, 0x012A, 0x015D) have no class: no new item for a unique.

## To see in game first (the developer probe, F7 > Developer)

1. **Beside probe: a second copy of the gun in hand** makes a second record of the gun in the hands, as `GiveItem` makes a
   gun, in a free cell. The log (`beside probe:`) gives both records for 90 seconds, on change: rounds, levels, which one is
   in the hands, the weapon object and its model.
   Questions: does the game make it; does the ring list both; does each keep its own rounds through firing and reloading;
   do they share levels; is each its own object.
2. **Beside probe: the copy wears another carried gun's model** puts another carried gun's model on the copy's object.
   Questions: does the copy show it in the hands and holstered, after a reload and a switch; does the first copy keep its
   own.

## The build, once the probe answers

1. Core: a named gun beside its base (`GrantWeapon` keyed by base and named id; offers of a named gun whose base is held;
   every lookup by base that must become one by instance), with tests.
2. Adapter: the grid's records tied to the run's guns one to one (the second record of a base is its named gun), each
   record's levels and rounds its own gun's; the named gun's model on its record's object from its own resource (the
   renamed copy), the base gun's look left the game's; its picture on its own (the menus already have it).
3. The user's own guns' drops: always in the shop (p2.drops), now that they can sit beside their base gun.
