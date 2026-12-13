YOUR OWN ANIMATION EDITS

This folder takes motion lists (.lmt) you changed: two melee slots swapped, a move trimmed
or retimed in the RE5 Animation Workbench, any edit of a list the game has. In a run, each
player whose costume holds the list you edited plays your edit.

What you share is only what you changed. When the game starts, Rogue Mercenaries compares
your list with the game's own copy of it and writes the bytes you changed beside it, in a
small .rmedit file. Another player's game builds your list again from their own copy and
that file, and checks that the result is byte for byte yours.

TO TRY YOUR EDIT

1. Make a folder here with your edit's name, for example Motions\Chris Hook-Straight swap\.
2. Put your edited list into it, named as the game's list: pl00action.lmt for Chris's
   melee (pl00action_events.lmt and the like work too). Another name works if an edit.json
   beside it names the list (below).
3. Start the game. Beside your list there is now pl00action.rmedit.
4. Play a run in a costume whose archive holds the copy you edited (Chris in his BSAA
   outfit, for a list taken from uPl00ChrisNormal.arc).

The log (%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log) says what happened, in lines
that start with "motions:" and "moves:":

  motions: Chris Hook-Straight swap\pl00action.lmt made into pl00action.rmedit ... from
           the game's pawn\pl\pl00\motion\pl00action ... raw slots 10 (86 -> 110 frames),
           18 (110 -> 86 frames)
  motions: on: "Chris Hook-Straight swap" (yours, ...)
  moves:   chris_bsaa ...: its own ... put in motion slot ...; your edit "Chris Hook-Straight swap"

TO SHARE IT

Share the folder without the .lmt: the .rmedit file (and edit.json if you made one). The
.lmt is a whole game file; the .rmedit holds only your changes. Players put the folder in
their own mods\Motions.

EDIT.JSON (optional)

  {
    "name": "Chris Hook-Straight swap",
    "lists": { "my melee.lmt": "pawn\\pl\\pl00\\motion\\pl00action" }
  }

"name" is what the log calls it (else the folder's name). "lists" names the list a file
edits, when its name does not.

GOOD TO KNOW

- Only in Rogue Mercenaries' runs (and online): the campaign and the game's own Mercenaries
  keep the game's moves.
- An edit goes only on the copy it was made from. Chris's Warrior and Heavy Metal outfits
  carry a longer pl00action than his BSAA outfit: the log says "another copy ... it stays
  as it is". Edit that copy too, in a folder of its own, to cover them.
- Only the game's own lists can be edited. A costume mod's own list, or another character's
  list named as this one, is mostly bytes the game does not have: it is left out, and the
  log says so ("match no copy of the game's ...").
- Character skills that play a move from the list play your edit: a skill that plays slot
  10 plays what you put in slot 10.
- One edit a list: two edits of the same copy, and the first folder by name is used.
- Change the .lmt and the .rmedit is made again at the next start; an .rmedit whose .lmt
  beside it no longer matches is left out. To turn an edit off, delete its folder (or its
  .rmedit): deleting only the .lmt keeps the edit on, as a shared one comes.
- Your edits are yours: they never go on another player's game online unless they have the
  folder too. On your screen the online partner plays your edit when their costume holds
  that copy.
- Animations converted from other games are for your own copy of the game only.
