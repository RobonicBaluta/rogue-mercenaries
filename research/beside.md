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

## What the probe showed (2026-12-02, the user's run on 0.3.4 + DLL F27CCBE3; adapter.log 10:23:31-10:24:08)

The user: "they all look the same, and I could switch to them no problem".

- **The game makes a second record of a gun** (verified-runtime): `beside probe: a second 0102 with 10 rounds -> made`, in
  a free cell (5), with its own weapon object (`object 0CDF8E80` beside the first's `0CB8BA60`). Three more presses made
  three more M92Fs (cells 7, 2, 4); none was refused.
- **The game gives the copy's object a model by itself** within about 30 ms of the record (`model 00000000` at 10:23:31.495,
  `model 1721BB70` at .524): the same model resource as the first's (one loaded model, shared).
- **Levels are per record**: the first `levels 0A000005 00000200`, every copy `00000000 00000000` (a new gun's).
- **Rounds are per record**: the first 50, the copy 10 (a fresh magazine), each unchanged while the hands switched. No
  shot shows in the window (no rounds count changed), so "through firing and reloading" is still unseen.
- **The ring takes both and the hands switch between them**: `hands` 1/2/0 move between the records at 10:23:39, :39.8,
  :44 and 10:24:02-08, and the user switched to each.
- **Question 2 did not run**: `beside probe: no other gun's object (00000000), ...` six times (10:23:33-10:23:53): no other
  kind of gun was carried (only M92F copies), and the button borrows another carried gun's model. Next try: carry a
  second, different gun, make one copy, then press the model button.

## The build, once the probe answers

1. Core: a named gun beside its base (`GrantWeapon` keyed by base and named id; offers of a named gun whose base is held;
   every lookup by base that must become one by instance), with tests.
2. Adapter: the grid's records tied to the run's guns one to one (the second record of a base is its named gun), each
   record's levels and rounds its own gun's; the named gun's model on its record's object from its own resource (the
   renamed copy), the base gun's look left the game's; its picture on its own (the menus already have it).
3. The user's own guns' drops: always in the shop (p2.drops), now that they can sit beside their base gun.

## The second half (2026-12-07, adapter.log 10:21:50-10:23:23)

The user: "carried shotgun and pistol, cloned pistol, shotgun model took over the other".

- **A model put on a record's weapon object stays** (verified-runtime): `beside probe: the copy wears 0104's model: yes`; the
  copy's object kept the shotgun's model (1539C0E0) through switching (hands 0/1/2) and firing; the first M92F kept its own
  (152EB630).
- **Rounds are per record through firing**: the copy 10 -> 2, the first 50 -> 49, each its own. No reload was seen.
- **Levels stay per record** (as on 2026-12-02).

## The build (2026-12-07)

- Core (`tests/test_beside_base.cpp`, `tests/test_gun_models.cpp`): `RunController::GunsBesideBase()` (weapons by id, not an
  online run). Then a gun takes the place of the run's gun of the same base and the same unique only; uniques are offered
  (rewards, stops, shop) when the run holds a gun of their base but never a unique it holds (`OwnsBase`, `OwnsNamed`); a hit
  or kill names the gun's instance (`HitContext`/`KillEvent::weapon_instance_id`), so a unique's traits and kill effects are
  its own; `DropWeapon` and the lost-gun prune go by instance (`InventoryPort::HoldsWeapon`); a gun placed by the core goes
  through `InventoryPort::GiveWeapon` with its instance; the carried layout keeps two cells of one item when they name two
  guns (`WantedCell::gun`).
- The unique's archive (`rm/gun_models.h`, `besidepack`): from the mod's uWpNN.arc, its model (the base gun's model path) and
  the textures it names that the archive holds, renamed under `pawn\wp\rm\<named id>\` (a long id by a hash), the model's
  64-byte fields to match; written to `<data>\generated\beside\<named id>.arc`, redirected as
  `Image\Archive\rmBeside_<named id>.arc` and loaded with the run's loads. The base gun keeps the game's own archive. A
  unique held alone still has its base gun's archive read from the mod (its sounds and motions too); beside its base gun it
  has its model and textures only (the base gun's sounds).
- Adapter: each grid record is one of the run's guns (`RecordGun`: a tag where the record is made, by cell over a stage
  change, a resume and the game's Organize screen; untagged, the plain gun first). Its levels (a unique's by its named id),
  magazine bonus, infinite ammo, level perks and named traits are its own; `DriveBesideModels` puts the unique's model on
  its record's object (`engine::LoadedModel` + `SetModel`) from the load after its archive was built (the next stage). The
  ORGANIZE rows name the unique; the game's ring and grid show the item's picture for both records (the unique's picture is
  painted on its base gun's cut only while it is the only gun of its base). The run's storage keeps which gun each stored
  record is too (`RunInBox::stashGuns`, the resume's `stash_guns`): out of ORGANIZE beside its base gun it is itself again,
  and when the game's item box closes each gun record, the grid's and the storage's, is the gun record it opened with that
  it matches (box_guns.h: same place, rounds and levels first; a record that changed side, the other side's with its rounds).
  Before 2026-12-22 a stored unique came back as the plain gun (Discord "Missing RPG and striker").
- Not yet: a unique's element tint on its model (gun_looks tints a gun folder's textures; its picture has it since the
  pictures below), its own sounds beside its base gun.

## The user's test (2026-12-07, adapter.prev.log 12:39-12:52)

The user: "It is the same model and everything is fine, but the icon is still the normal pistol. ... are you sure the red9
is the red9?"; the pierce "neither did that"; after switching back and forth "the red9 took the appearance of the normal
pistol".

- **The Red9 was on the wrong gun.** In the RE4 VR pack (Nexus 196) uWp02.arc (the M92F's) is RE4's plain Handgun
  (textures `wep_002_handGun_*`) and uWp11.arc (the SIG P226's) is the Red9 (`wep0300_*`; the pack's own item picture in
  the P226's cut is the broom-handle Mauser). The `red9` unique is the SIG P226's now (write_perks.py). Two plain-looking
  pistols explain "the same model" and, likely, "took the appearance of the normal pistol": the log has no line of its
  model going back; `DriveBesideModels` now logs each record's object, model and hands when they change (40 lines a match)
  and any re-dress.
- **The pierce fired** (`level perks: the m92f's shot goes through to ...`, 12:40:17, 2 behind) but its damage
  (`DotDamage`) has no reaction unless it kills, so nothing showed. The one behind now staggers (`React` Yoroke, else
  Knee); the log names the unique and the reaction.
- **The pictures** (static, research/re5-engine-map.md "The HUD's item pictures"): the cockpit has one picture sprite per
  item and the ring and the grid copy its rect for any record of that item. The unique's picture now goes in a spare spot of
  the item sheet (`gunlooks::SetSparePictures`: (772,1628) and (876,1628), the only 102x102 spots empty in the game's sheet
  and clear of hud_names' spare boxes; a third unique beside its base gun shows the base gun's picture, logged), with its
  element; the base gun's cut keeps the base gun's picture and element. hooks_combat.cpp: the ring's call is made with the
  sprite's rect moved to the spot while the unique's record is in the hands (and put back after), and the grid's cell of the
  unique's record gets the moved rect after the game filled it. Not covered: the Organize/item box screens' pictures (their
  own table, `0x01128C70`).
