YOUR OWN GUNS

Each folder here is one gun of your own: a model you made in Blender (with the Albam add-on)
on one of the game's guns, its base gun. In a run it is a named gun of its own, with the
look of your model.

A gun's folder holds:

  gun.json      the gun file (below)
  uWp02.arc     the archive you exported from Blender (the base gun's name: uWp02.arc
                for the M92F; another name works if the gun file says it, or if it is the
                only .arc in the folder)
  picture.png   its inventory picture, 102 x 102 with a transparent background (optional:
                without it the gun shows its base gun's picture)

The gun file, gun.json (the folder's name is its id; only "name" and "base" are needed):

  {
    "name": "My Pistol",
    "base": "m92f",
    "description": "What it does, in one line.",
    "author": "Your name",
    "archive": "uWp02.arc",
    "picture": "picture.png",
    "magazine": 5,
    "damage_pct": 10
  }

"base" is a gun of configs\weapons.json: m92f, h_and_k_p8, sig_p226, m93r, ithaca_m37, m3,
jail_breaker, hydra, vz61, h_and_k_mp5, sig556, ak74, s75, dragunov, psg1, m29, l_hawk,
m500, grenade_launcher, and the others listed there. Its stats are those of the named guns
in configs\weapons.json: "damage_pct", "magazine", "reload_on_kill", "pierce_pct" with
"pierce_count", "knockdown", "headshot_kill", "infinite_ammo", "uniques", "affixes" and
"rarity". A gun file the game refuses is left out, and the log says why
(%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log, lines "custom guns:").

To try it: play the Tester character (adapter.json "test_character": true), open TESTER,
TEST WEAPON and pick your gun (marked YOURS). Its model loads from the next arena on. For now
it comes only that way: where your guns drop in normal runs comes next.

The round trip first: in Blender, import the base gun's archive with Albam from the game's
nativePC_MT\Image\Archive folder, export it unchanged into a folder here (Custom\test\) with
a gun file, and pick it as above. It must look exactly like the base gun. Then model.
