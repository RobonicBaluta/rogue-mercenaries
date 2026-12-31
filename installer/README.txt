ROGUE MERCENARIES {VERSION}
A roguelite mod for Resident Evil 5 (Steam). This is an ALPHA: expect bugs and crashes,
and please send your logs (see "When something breaks").

WHAT IT IS
  A run is a chain of arenas: Mercenaries stages and campaign areas, picked on a
  branching run map, with a boss every fourth arena. The mod spawns the enemies and
  there is no clock; from the second arena on, enemies from other stages join in, and
  later arenas get harder. After each arena you pick a reward, shop with the run's
  supplies, and choose the next arena. A run banks Credits, which unlock perks and
  weapons in the mod's menu. You start with Chris and Sheva; every other character and
  skin is earned, and its locked row says how (some are secret).

ONLINE CO-OP (AN EARLY TEST, NOT FINISHED)
  Online co-op is not a finished feature yet. Expect bugs, the two screens disagreeing
  now and then, and runs that stop; please send the logs from both PCs when it happens.

  Both players need separate Steam accounts with RE5 and the same version of this mod.
  Open PLAY GAME > ROGUE MERCENARIES > ONLINE CO-OP on each PC. The host presses HOST: a
  public lobby opens, and the tiles under its title set the run (ARENA, LENGTH,
  ASCENSION, RANKING; A on a tile opens its choices). View (M) makes the lobby FRIENDS
  ONLY, RB invites a friend through Steam, and LB posts it with a JOIN link in
  #online-search on the mod's Discord. The guest picks the host in BROWSE HOSTS or chooses QUICK JOIN; a
  friend's Steam invite opens a box in the game (A JOIN), and Steam's JOIN GAME on the
  host's name joins too, starting RE5 if it is closed.

  In the ROGUE LOBBY each player picks a character, skin and perks and presses READY.
  Online has rewards, the shop (items, upgrades, refines and guns), perks, specials,
  chests and keys, the score, and a vote for the next arena on the run's map. Each of
  you has a wallet. GIVE sends 1,000 Naira to your partner. ORGANIZE moves and sells your
  items, loads a gun with its rounds, and has a TEAM BOX you both share: put ammo, healing
  items or grenades in, and either of you takes them out at a shop.

  A run starts on one of the five Mercenaries stages RE5 plays online (Public Assembly,
  The Mines, Missile Area, Ship Deck, Prison); its routes also go to campaign areas,
  as solo runs do: Civilian Checkpoint, The Bridge, Shanty Town, Drilling Facilities,
  the campaign's Ship Deck, Missile Area 2nd Floor, Engine Room, Caves and Last
  Platform, and four more with other enemies than the Majini: the campaign's Village,
  Ancient Village, Worship Area and Power Station. Both PCs load the area; each player
  starts at its entrance. "campaign_arenas": false in the host's adapter.json keeps
  them out.
  Each stage and area brings its own enemies, as offline: the Majini and their
  variants, the big ones (Executioner, Chainsaw Majini and the rest), elites. Since
  0.3.9n also the named Majini (Shield, Bomber, Brute, Runner, Leech), plagas, big ones
  breaking in mid-arena and the host's mods\Enemies enemies.
  "online_more_enemies": false in the host's adapter.json keeps it to the basic Majini.
  A run of 4, 8 or 12 arenas ends on a boss; ENDLESS goes on until both of you fall.
  At the end each player banks the Credits they earned.
  Real bosses, in every package since this version (test builds had them first; on
  a host with "online_bosses": false in adapter.json every arena is a regular one):
  each boss arena offers two, as solo runs do (arena 4 the Uroboros,
  U-8 or Popokarimu, arena 8 Uroboros Mkono, Uroboros Aheri or Jill, arena 12 Uroboros
  Wesker, then Wesker if you beat both alternates), fought on both screens with the boss
  bar; a boss beaten counts for both of you. Once you have won a boss arena, one of its
  two is its NIGHTMARE, online too since 0.3.9n.
  A test build's host can turn the bosses off with TEST BUILD in ONLINE CO-OP, and open
  a run at any of them with the lobby's START AT tile (it banks and posts nothing).
  DAILY FOR TWO, a door in ONLINE CO-OP, opens today's daily for two at once: the day
  picks both characters, their perks, the first map and the length; one try a day each.
  "?" stops come up on the run's map: each of you has one vote for its choices, a split
  vote is drawn at random. Each player gets their rewards and a share of the Naira.
  START's ROGUE: RUN (or F7) opens the RUN card: MOVE ME moves only you; END THIS ARENA
  (after a minute with no kill) and SAVE AND LEAVE ask your partner, who holds A to
  agree. STUCK? shows on both screens after 90 s without a kill.
  If one player falls, the other can finish the arena; the next arena brings them back.
  If the connection drops from arena 2 on, both games go back to ONLINE CO-OP by
  themselves: the host's game hosts the saved run again, the partner's looks for it for
  up to 5 minutes and shows REJOIN; A rejoins and the stopped arena starts again.
  A player without Rogue Mercenaries can't join a Rogue lobby (NO ROGUE MOD).
  If the run stalls, send adapter.log from each PC and say which player hosted.

TEST BUILDS (CLOSED BETAS)
  A test build sends each online session's logs, and a crash's, to the mod's makers by
  itself (the logs only, and after a crash its small dump: where each of the game's
  threads stood, no Windows user name, no leaderboard key), says so the first time,
  and shows LOGS SENT with a short code: give that code with your report. MOD
  SETTINGS > SEND LOGS turns it off; SEND LOGS NOW sends them by hand. ONLINE CO-OP >
  TESTS lists the version's online checks: mark each WORKED, DIDN'T or NOT TRIED, and
  your marks go with your logs. After an online run, back in ONLINE CO-OP, YOUR ONLINE
  RUN asks once about what you just played: A on ALL OF IT WORKED, or mark each; B skips
  it. What you answered isn't asked again until a version changes it.

THE LADDER
  Your first runs are 4 arenas long and end on a boss. Beating bosses opens harder
  alternate bosses and longer runs (8 and 12 arenas, with a boss on every fourth arena).
  A 12-arena run that takes the alternate boss on both arena 4 and arena 8 gets a 13th
  arena. Beating an 8-arena run also opens ENDLESS: no last arena, the run ends when you
  fall, with a boss every 4 arenas, stronger each time round. START RUN asks for the run
  length once a longer run is open, and the results screen after a run says what a boss
  win opened. The bosses and campaign areas carry the game's own names (until this
  version two Uroboros had each other's names, and U-8 was called a giant Uroboros).
  Beating Uroboros Wesker opens ASCENSION, at the top of RUN LENGTH: 15 levels, each
  adding a debuff to the ones before it (the box lists them) and paying 10% more
  Credits. A 12-arena run won at the highest level open opens the next, and a
  character's tile in CHARACTERS shows the highest level it won. On the leaderboards a
  level's score counts 10% more a level. Online co-op plays at the host's level; daily
  and style runs have none.
  Since 0.3.9d every boss arena offers two bosses; once you have won it, one of the two
  is its NIGHTMARE, a harder fight that pays more (see New in 0.3.9d). Online runs with
  bosses have them too since 0.3.9n.

REQUIREMENTS
  - Resident Evil 5 on Steam, the current build (Steam build 11465250, re5dx9.exe 1.0.0.129).
    On any other build the mod switches itself off and the game runs as usual.
  - Windows 10 or 11.
  - A keyboard, a controller or a mouse (the mouse works on the mod's menus and screens).

INSTALL
  1. Close Resident Evil 5.
  2. Extract this whole ZIP to a folder (do not run it from inside the ZIP).
  3. Double-click Install.bat. It finds the game through Steam and asks before doing
     anything unusual. If Windows warns about an unknown file, choose "More info" then
     "Run anyway". The scripts are plain text in the "installer" folder if you want to
     check them first.
  The installer also copies your RE5 save to %LOCALAPPDATA%\RogueMercenaries\save-backups
  before anything else. The mod is designed never to write your game save during a run.
  Installing over an earlier version is fine, and your progress (Credits, unlocks) carries over.
  If the game folder already has a dinput8.dll from another mod (input fixes, Enhanced
  Movement, a plugin loader), Install.bat moves it into the plugins folder as
  previous-dinput8.dll: Rogue Mercenaries loads it from there, so that mod keeps running
  (see OTHER RE5 MODS below). Uninstall.bat puts it back.

OPTIONAL: COSTUME MODS
  A few skins wear a costume mod made by someone else (Excella Experimenter, Jill
  Classic, Sheva Hound Wolf Squad, Rebecca Winter, Wesker RE4), and Leon S. Kennedy and
  Ada Wong are characters from mods. None
  of them come with this package, and the mod plays fine without them: SKINS lists such
  a skin in red. Press it for its MOD screen: OPEN ITS PAGE (download it there, and
  endorse its creator), OPEN ITS FOLDER, and CHECK AGAIN. New in 0.2.71: a skin
  or character still locked opens it too, so its mod is ready when you unlock it. The
  mods folder is
    Resident Evil 5\RogueMercenaries\mods
  Put the download in there as it is, or extract it into that same folder yourself. A
  .zip (or .7z, .rar) put there is unpacked for you into a folder of its name, and any
  folders inside it are fine. Only the costume
  is used, only while you wear that skin; nothing in the game's own folders changes. For
  Leon, put his Main Files there too; for Wesker RE4 and Ada, all of their files (their
  voice lines). A costume mod you already installed into the game (with Fluffy Mod
  Manager, or by hand into nativePC_MT) is found too, but then the original outfit wears
  it everywhere.
  New in 0.2.72: on a Steam Deck a .zip is unzipped too (unzip a .7z or .rar there
  yourself); an updated version of a mod is found even when its files changed size; and
  once a mod is found, SKINS and CHARACTERS show its own picture, even while that skin
  or character is still locked. Ada's pictures come with this download (her mod has
  none).

OTHER RE5 MODS (THE PLUGINS FOLDER)
  Only one dinput8.dll can be in the game folder, and many RE5 mods (input fixes, Enhanced
  Movement, plugin loaders) come as one. Rogue Mercenaries' dinput8.dll is a plugin loader
  too: when the game starts it loads every .dll and .asi file in the plugins folder next to
  re5dx9.exe (and .asi files next to re5dx9.exe), as the RE5 plugin loaders do.
    - Another mod's dinput8.dll: move it into plugins, under its own name (dinput8.dll)
      or any other, for example InputFix.dll. Or put that mod's whole folder into plugins
      as it comes (new in 0.2.71): its dinput8.dll and .asi files load from there, with its
      own files beside them. If it came with a plugins folder of its own, those files go
      in plugins. When it handles the controls itself, the game's input goes through it;
      with several such mods, through each in turn.
    - A plugin (.dll) or an .asi file: put it into plugins.
    - Enhanced Movement (Nutelcio's, Nexus mod 1142): put its download, as it comes, into
      RogueMercenaries\mods\Enhanced Movement, like a skin's. Nothing else: not its
      dinput8.dll, not its plugins or nativePC_MT folders. The first start unpacks it;
      from the next one it runs. MOD SETTINGS says ENHANCED MOVEMENT LIMITED IN RUNS when
      it runs (in a ranked Rogue run its dodge, gun and speed changes and drone are off;
      an UNRANKED run keeps them), or what is missing and the one thing to do. Installed already the way its
      own page says? That works too (its dinput8.dll is a plugin loader: it loads Rogue
      Mercenaries from plugins, so keep RogueMercenaries.dll there).
    - Project Bingo (RE4 Enemies) by Cixon64, Toukii and iZacky (Nexus mod 1326): put its
      download, as it comes, into RogueMercenaries\mods\Enemies\Project Bingo. Nothing
      else: the MT Framework Extender its page asks for is not needed, Rogue Mercenaries
      starts the mod itself. The first start unpacks it; from the next one it runs, and
      MOD SETTINGS says PROJECT BINGO RUNNING, or the one thing to do. Online it plays
      when both PCs run the same Project Bingo (V3 READY in the lobby). The Zealots need
      the 4GB Patch (below) on re5dx9.exe. If the Extender's dinput8.dll took the place of
      this mod's in the game folder (no ROGUE in the menu), copy this package's
      dinput8.dll there again.
    - Another mod's dinput8.dll that loads other mods (the QoL fix, a plugin loader, an ASI
      loader): keep it in the game folder if you like and copy everything but this
      package's dinput8.dll; it loads Rogue Mercenaries from plugins (RogueMercenaries.dll,
      or RogueMercenaries.asi for an ASI loader). With this package's dinput8.dll both
      copies are left out, and only one copy ever runs.
  The log (adapter.log, see WHEN SOMETHING BREAKS) lists every file loaded from plugins,
  or why one was not.

WHICH FILE OF A MOD PAGE
  A mod page often has several files (versions, variants for another costume). The SKINS
  screen's MOD page names the one Rogue Mercenaries supports, with its version: get that
  one from the page's Files tab. A unique gun's look needs exactly that file.

THE MODS FOLDER, READY FOR YOUR DOWNLOADS
  Resident Evil 5\RogueMercenaries\mods comes with a folder for each supported mod:
  Skins\<name> for a costume, Weapons\<name> for a gun pack. The note in each says which
  page and which file to get; HOW TO ADD MODS.txt lists them all. Either drop the download
  into its folder as it is, or extract it into that folder yourself. The game unpacks it
  there when it starts, a .zip, .rar or .7z alike, on any Windows and on a Steam Deck.
  A skin's MOD screen opens its folder (OPEN ITS FOLDER) and says if a download could
  not be unpacked, and why. Mods you added before, anywhere in the mods folder, are
  still found.
  Custom is for guns of your own, made in Blender: its README.txt says how.
  Motions is for your own animation edits (a motion list changed in the RE5 Animation
  Workbench, two melee moves swapped): the game keeps only the bytes you changed, in a
  small .rmedit file you can share. Its README.txt says how.
  Enemies\<name> is for an enemy mod (Nemesis, the Regenerator...): it fights as an
  enemy of its own in some arenas of offline runs, wearing the mod only there. Nemesis
  is a boss too: a SHORT run's arena 4 can offer him once you have beaten Uroboros.
  Maps\<name> is for a fan-made map (The Alleyway, RE4 Castle...): an arena of its own
  in offline runs, beside the stage its maker made it over. Maps are read as the game
  starts, so start it once more after it has unpacked one. A big map needs the 4GB
  Patch (below); MOD SETTINGS' FAN MAPS line says which were found and which wait for it.

PLAY
  Start Resident Evil 5 from Steam. "Rogue Mercenaries" appears at the top right of
  the game's menus (MOD SETTINGS > TOP RIGHT TEXT shows it always, or hides it).
  In the Play menu choose ROGUE MERCENARIES: it is the last row (press Up from the first
  row). Then:
    CONTINUE RUN - only after a run was interrupted (a quit or a crash): the arena you
                   left starts again, or the screen between arenas you left, with the
                   same offers.
    START RUN    - starts a run with the selected character.
    PLAYERS      - 1, or 2 on a split screen (see TWO PLAYERS below).
    PLAYER 1     - with 2 players, in place of CHARACTERS: each player picks a character
    PLAYER 2       and a skin on the same screens. PERKS then asks which player first.
    CHARACTERS   - pick a character and a skin. Most skins change how the run plays
                   (the line under each skin explains it). RANDOM, the first tile,
                   draws who you play as the run starts; X on a character's tile
                   leaves them out of the draw.
    PERKS        - three slots: Style, Supply, Support, and your skin's build. A on a
                   slot lists its perks: A wears one, or buys and wears one with
                   Credits; A on the worn one takes it off.
    SHOP         - spend your Credits: the guns and the perks for sale, a tab each kind
                   (LB and RB, or Q and E, change tabs). MUSIC, when the package has
                   albums: the Rogue soundtracks; Y plays a taste of each song. VOICES:
                   who the Merchant and the announcer are; Y lets one speak. LOOKS: the
                   Field Crate (gun finishes and name looks, its odds shown) and the
                   poses your character plays at a stage clear.
    STATISTICS   - your records, the best daily and style runs, and your last run.
    LEADERBOARDS - the online leaderboards: today's daily, online runs, today's daily
                   for two, solo runs by length, endless, split screen and style runs,
                   everyone's best and your own place, a tab each (LB and RB, or Q and
                   E). RT (C) picks a length on ONLINE and SPLIT SCREEN. Press a board's
                   first row to load it again.
    MOD SETTINGS - in tabs (LB and RB, Q and E, or click one).
                   HUD: HUD picks who draws your health, ammo and the enemies left in a
                   run, ROGUE (the mod) or RE5 (the game); HUD SIZE, MENU TEXT, and TOP
                   RIGHT TEXT: the "Rogue Mercenaries" line ALWAYS, on the MENUS ONLY
                   (from the start: gone while you play) or HIDDEN.
                   GAME: sniper aim, hit shake, the hourglass signs, and GUNS GO TO: where
                   new guns go in the bag (the D-pad's or the keys' first four).
                   KEYS: the mod's keys and combos. A, then the new key or mouse button;
                   X picks the controller's combo (LB with one more). A key RE5 also has
                   says which of its actions, and asks KEEP IT or PICK ANOTHER.
                   SOUND: MASTER, MUSIC VOLUME, EFFECTS, CHARACTER VOICES, AMBIENCE and
                   MENU SOUNDS (on top of RE5's OPTIONS), the two voices, STYLE VOICE and
                   CUES (short sounds: your skill is ready, the last enemy, an hourglass,
                   a curse). MUSIC opens the MUSIC screen (below).
                   ONLINE: NAME (yours on the leaderboards, picked a letter at a time),
                   LEADERBOARDS ON or OFF, and the rest of online play.
                   MODS: what the mod says of the other mods it found.
                   HELP: MAKE A BUG REPORT puts your logs, settings and progress in
                   rogue-mercenaries-bug-report.zip and opens its folder.
    CREDITS      - the people whose work is in the mod: its makers (MrPatriot made the
                   skins' portraits), the mod makers, the libraries, the fonts and the
                   game. Press a mod to open its page.
  Arrow keys move, Enter confirms, Esc goes back (on a controller: the game's own menu
  buttons). F7 opens the Rogue menu from the game's menus.
  In an arena, the game's pause screen (START, Esc) has a ROGUE: RUN row, and F7 opens
  the same RUN card: MOVE ME (to the nearest spawn point with no enemy on it), END THIS
  ARENA (after a minute with no kill: the kills pay, no clear bonus), SAVE AND LEAVE
  (the run waits on CONTINUE RUN), ABANDON RUN (hold A) and MAKE A BUG REPORT. When
  nothing happens for 90 seconds with enemies left, a STUCK? card offers the same way
  out: hold Y (F) to be moved, hold X (R) to end the arena.
  The MUSIC screen: the View button (M on the keyboard) opens it from any Rogue screen,
  the run's SHOP and map too. A cover for MERCENARIES THEME, BATTLE THEMES, MERCENARIES
  REUNION and each album: A switches a cover on or off (several on take turns at random)
  or buys a locked album with Credits; X plays a taste of each song; Y lists an album's
  songs to play, start to end. An album plays in the arenas, the boss fights and the
  menus, its shop songs in every shop and on the run's map, with the game's music faded
  out.

ONLINE LEADERBOARDS
  Your finished runs go to the online leaderboards, from the menus, never in a fight.
  It is on from the start: the Rogue menu says so the first time it opens, and MOD
  SETTINGS turns it off or changes your name (MERCENARY_ and four letters until you
  pick one).
    - What is sent: your name, a random ID made on your PC, the mod version and the run
      (character, outfit, length, perks, and each arena's score, time and kills).
      Nothing else: not your Steam account, your save or your files.
    - Runs wait on your PC while you are offline and go out later.
    - The unlocked package never sends runs, nor does a run played with developer
      settings (invulnerable, a damage multiplier, the Tester).
    - An UNRANKED run (the RANKING row of RUN LENGTH, DAILY RUN or STYLE RUN) is never
      sent either: it is for playing with your mods as you set them.
    - MOVE WHILE AIMING and Enhanced Movement both count as WITH EM. LT (Z) on the
      leaderboards shows ALL, WITHOUT EM or WITH EM.
    - Online runs have their own board, ONLINE (and DAILY FOR TWO for the daily for
      two); split-screen runs theirs, SPLIT SCREEN. An online run shows as soon as one
      player's record is in, with the partner named, and becomes the pair's one row
      when the other's comes. One player in both seats counts once (BOTH SEATS).
      ONLINE CO-OP has a LEADERBOARDS door, and every board is on a web page too:
      https://152.70.9.24/boards
    - Fair play: changed rule files or an older save put back keep a run off the
      boards; one over the rules' most or with a trainer's marks waits for a look (a
      card in the game says why).
    - Your player file is %LOCALAPPDATA%\RogueMercenaries\leaderboard.json. Keep it to
      keep your place: it holds the secret that proves your runs are yours.

  In a run:
    - The big number at the top is how many enemies are left in the arena (in a boss
      arena: the boss's health).
    - The ring at the bottom right is your health, with your gun and its rounds in it. Its
      tag has the number: "1,200 / 1,500", and "x1.5" when your most is not the usual
      1,000. Your partner's health is above it. MOD SETTINGS > HUD brings the game's own
      ring and numbers back.
    - Solo and online players see ARENA INTEL on their own screen, with shared supplies
      and keys, arena rating and personal combat stats. In split-screen, shared counters
      sit at the divider. Each player's half has compact icons for their own stats.
      MOD SETTINGS > HUD SIZE changes how large all of it is.
    - Chests (clock statues) give supplies and items. Most need a key; Majini
      sometimes drop keys.
    - Keys 1 to 4 pick the first four inventory cells.
    - Sniper rifles aim over the shoulder like any gun. While aiming, press Z (the right
      stick's click on a controller) to look through the scope, and again to leave it.
    - Skins with a special: Q on the keyboard, or LB+RB together on a controller. A
      second special: X, or both sticks pressed together.
    - Character skills: every character has one skill on LB+RB (Q) from the start of a
      run. Its ring fills from your own kills, the clock, melee kills, headshots, a quick
      streak or the damage you take, and the line under the ring says how far it is
      ("7 / 10 KILLS", "44 S", "2 OF 3"). The charge carries from arena to arena. A
      skin's own special moves to LB+R3 (X). The shop sells two levels for each move:
      Lv 2 adds a trick and charges it 25% faster, Lv 3 adds another and hits 50%
      harder. A character with several moves levels each one on its own.
        Chris: One-Two Haymaker (10 kills). Sheva: Scout's Mark, every hit on the 5
        nearest enemies crits for 10 s (20 s). Jill (BSAA): Sweep and Flip (12 s). RE4
        Wesker: Cobra Chain (12 kills). Josh: Maximum Straight (5 melee kills). Barry:
        Demolition Charge, holds 2 (one per 10 kills). Rebecca: Field Surgery, heals her
        and her partner 40% and ends burns and chills (100 s, 3 s less a kill). Excella:
        Disco Spin (4 melee kills). Leon: Lucky Break, 3 kills in a row make his next 6
        shots crit for triple damage. Ada: Assassin's Mark, 5 headshots for 8 s of
        shots that kill enemies under half health. HUNK: Umbrella Strike (20 kills).
        Claire and Krauser keep their specials. Piers: his Overcharge bolt on the
        button, holds 3 (one per 10 kills). Sherry: G-Virus Surge (10 kills), for 10 s
        each kill heals her 10% and no hit makes her flinch.
      Turning skills off: configs\skills.json. "enabled": false at its top turns them
      all off; a character's own "enabled": false turns theirs off; a skin set to false
      under "skins" plays without it. Off, everything is as it was before.
    - Between arenas, choose a reward, visit the SHOP and vote for the NEXT ROUTE.
      ORGANIZE INVENTORY opens your nine-slot grid in solo, couch and online play.
      In solo, ITEM BOX opens RE5's own screen for combining items when available.
      MOD SETTINGS > MENU TEXT changes the Rogue menu text in all three modes.
    - A weapon upgrade adds damage, and more rounds and a faster reload as far as that gun
      has levels left (a few guns, like the Px4 and the launchers, have none). Upgrades are
      only offered for guns you still have.
    - New in 0.2.7: the guns the game gives no levels get their own with each upgrade (the
      SHOP's upgrade line says what): the Px4 and Samurai Edge more crits, a headshot now
      and then giving its round back, supplies a kill and more rounds; the Gatling more
      damage the longer it fires, staggers and crits; the longbow hits the one behind the
      target and every few hits an arrow explodes; the stun rod's stun lasts longer, jumps
      to those around and stunned enemies take more; the grenade launcher a free round now
      and then, a wider blast, burns or poison and more rounds; the rocket launcher a wider
      blast and a second rocket an arena at level 3, a third at level 5; the flamethrower
      more fuel, a faster refill and a longer flame (10 m at level 5).
    - New in 0.2.7: the flamethrower burns everything in its flame, bosses and big enemies
      too, whatever its element, and its damage shows on the panel. Incendiary sets a fast
      burn, Toxic a poison that stacks once a second and lasts until the enemy dies, and
      Plague's victims let out a green cloud. Burns and poison hurt bosses as well (they
      end when a boss goes down for its next phase), and Jill and Wesker flinch when the
      flame takes a share of their health in one go.
    - New in 0.3.0a: a gun with an element shows it. Its picture in the inventory takes
      the element's colour and badge (flame, bolt, snowflake, blast, drop), and its model
      takes the colour. "gun_looks" in adapter.json turns each part off or makes it
      stronger (README.md).
    - New in 0.3.0b: an enemy shows its status by colour: orange while it burns, icy blue
      while frozen, green while poisoned, back to normal when it ends; an elite keeps a
      faint tint of its element. The effects that played on them are off
      ("element_lights": true in adapter.json brings them back).
    - New in 0.3.0b: charms, items that take a cell of your grid and work while you carry
      them. Clubbin' Sheva's Fidelity Card (every third chest a rare weapon or better),
      Wesker's Perfection, the Uroboros Virus (kills make him stronger, a hit clears it),
      Ada's Grapple Gun (no grab holds her, the special button flips her clear).
    - New in 0.3.0b: Squad Tactics' hand grenades burst into four bomblets that hurt
      enemies only; the Grenade Pouch's grenades hit harder and wider, the Flash Pouch's
      stun the masked Majini too and for longer, the Fire Pouch's burn like the element;
      the Ammo Belt's stacks are 50 percent larger, the first ones too; Scavenger's guns
      refill a little by themselves when everything is empty.
    - New in 0.3.0b: a Supply perk's gun of your starting gun's kind takes its place,
      better, so no run starts with two guns of one kind.
    - New in 0.3.0c: dogs (the Adjule) join the enemies: on The Bridge and the Ship Deck
      from the second threat level, in every arena from the third, and more of them the
      higher the tier.
    - New in 0.3.0c: Perfection is epic; the Uroboros Virus stacks to 30 (the same total
      as before, slower), and the info panel counts its stacks like ammo. At 30 stacks
      Midnight Wesker's burst button turns him into Uroboros: everyone freezes while the
      camera turns around him, then 12 seconds with no damage, no flinch and no grab,
      his other button lashing everyone ahead. It comes back 120 seconds after it ends;
      burst works all the while.
    - New in 0.3.0c: a Majini that grows a Plaga out of its neck fights on again and
      counts when the Plaga dies (0.3.0b killed it as the Plaga came out).
    - New in 0.3.0c: the Cryo, Toxic and Shock flamethrowers keep the flame's sound; a
      Cryo freeze now holds every enemy still, not only the Majini.
    - New in 0.3.0c: a charm shows its picture in the match's grid as in ORGANIZE.
    - New in 0.3.0c: the Drilling Facilities refuse the jump down at the boat's mooring,
      and a jump down that holds you for 6 seconds puts you back at the arena's start.
    - New in 0.3.0d: fewer dogs at once (3 at most, 4 with two players), and they grow
      less steeply with the tier.
    - New in 0.3.0d: Classic Jill's Last Escape is RE3's: a Perfect Dodge special (dodge
      a blow as it lands, those near freeze, her next 3 shots crit) and a Reloading Tool
      that mixes grenade launcher rounds (flame, acid, freeze) every 8 kills. No more
      three elements on every gun; handguns, shotguns and launchers.
    - New in 0.3.0d: Sheva's Scavenger and Ada's Separate Ways no longer turn pickups
      into ammo: Scavenger's kills may refill a third of her gun, Ada's rifle headshots
      give their round back.
    - New in 0.3.0d: Hound Wolf Sheva's Incendiary is on her flamethrower and launchers
      only, and Winter Rebecca's Cryo on her rifles and handguns only; their other guns
      keep the element they rolled.
    - New in 0.3.0d: Midnight Wesker's Uroboros kneels, stays down and rises (no dash),
      the virus covers him in a dark crimson crust, his strike no longer turns him
      round, and as it ends the virus leaves him with a stagger.
    - New in 0.3.0e: Uroboros Wesker is less tanky (8000 health, body hits count for 60
      percent), and his arm dance, which could throw you off the platform, is gone.
    - New in 0.3.0e: Midnight Wesker's Uroboros is the real thing: he becomes Uroboros
      Wesker (the boss's own body and tentacle mass on his shoulder), his strikes are the
      boss's lash, ground slam and javelin with the boss's own effects, and the crust and
      the red lines over the screen are gone. It hits about twice as hard (blast 1500,
      lash 1400, slam 1680, javelin 2100), every hit lands with a jolt (the enemies and
      his swing stop for a split second, the controller rumbles, slams and javelins
      explode), lasts 25 seconds and comes back 30 seconds after it ends.
    - New in 0.3.0e: fewer dogs: 2 at once at most, with two players too, rarer, and in
      every arena only from the highest threat level.
    - New in 0.3.2m: money is Naira at the game's own prices (a handgun 2,000, a
      launcher about 10,000, a kill 125, an arena 2,000), shown with K and M when it
      gets big.
    - New in 0.3.2m: ORGANIZE works like the game's: combine herbs, put stacks together,
      and sell or store the gun in your hands (you switch to your next gun or the
      knife). Every item has its name, a price when sold and an icon; the flamethrower
      has its own picture.
    - New in 0.3.2m: the SHOP's upgrade line names the gun; a full magazine stays green
      after an upgrade, and an upgrade past a gun's last level raises damage, fire rate,
      reload, capacity, crits and pierce.
    - New in 0.3.2m: mini-bosses, very rare: an enemy with a trick (armored, swift,
      regenerating or vampiric), more health and a name over it. Keys are rarer.
    - New in 0.3.2m: Business Sheva starts with a VZ61.
    - New in 0.3.2m: Midnight Wesker's Uroboros form stands, waits and readies with the
      boss's own moves between strikes instead of freezing, and his arm keeps moving.
    - New in 0.3.2m: everyone can throw a hand grenade into U-8's mouth: walk up to it
      while it is down. In co-op, U-8 no longer stands frozen holding a fallen player.
    - New in 0.3.2m: the last enemy is found or finished sooner: far and untouched for
      20 seconds it is pulled towards you once, then finished; untouched for a minute
      anywhere, it is finished. Red markers point at the last two after 8 quiet seconds.
    - New in 0.3.2m: in co-op, enemies leave a fallen player and go for the one still
      standing.
    - New in 0.3.2m: online: every character and skin, mod skins included. Once both
      players are in the lobby, the ROGUE LOBBY lets each choose a character and perks
      and press READY; the arena starts when both are ready. The host's arena and the
      online arena list show the stage's picture.
    - New in 0.3.2m: online plays more like solo: perks, traits, kill streaks and crits
      on hits, damage taken with defensive perks and cheat deaths, a build's heals, and
      the host's unlocks (elites, Exotic refines, harder bosses). A purchase that cannot
      be delivered is refunded, a reward that cannot be placed pays Naira, and a failed
      spawn no longer ends the run.
    - New in 0.3.2m: online needs the same build on both machines: two different builds
      no longer join each other.
    - New in 0.3.2n: online, each player plays the character and skin they chose in the
      ROGUE LOBBY (the guest's choice no longer landed on the host's seat), and INVITE A
      FRIEND works: the invited friend gets the private lobby's seat.
    - New in 0.3.2n: Midnight Wesker's Uroboros form plays its moves with Enhanced
      Movement installed too, and when the form ends he keeps his own size and stance.
    - New in 0.3.2n: NEXT ROUTE shows each arena's picture. A map the game has no
      picture for gets one from your own game the first time you play there (after six
      quiet seconds; kept in %LOCALAPPDATA%\RogueMercenaries\map_pictures).
    - New in 0.3.2n: online, an enemy stuck far from both players is brought closer and
      the last untouched one is pulled in, then finished, as in solo. An online arena
      that stops (the partner left) banks the run and opens ONLINE CO-OP six seconds
      later instead of leaving you in the game's own Mercenaries.
    - New in 0.3.2n: a new look for the Rogue screens. Every amount has the Naira sign
      before it, and every prompt is a controller button (A, B, X, Y, LB, RB, the
      D-pad).
    - New in 0.3.2n: the SHOP is tiles under category tabs (LB and RB move between
      them); an upgrade shows its levels, and the description what you keep after
      paying. X gets new stock and Y opens ORGANIZE from anywhere in the shop; X rerolls
      a reward.
    - New in 0.3.2n: NEXT ROUTE is the run's map: every arena, the road you took with
      its ratings, where you are, the choices lit up and where the bosses wait.
    - New in 0.3.2n: the arena box names the arena, the enemies left and your rating at
      its top, with the messages under it.
    - New in 0.3.2n: the ROGUE LOBBY shows the arena and both players' cards (character,
      skin, perks, READY): A chooses a character, X the perks, Y is READY, B leaves, and
      RB invites a friend to a private lobby.
    - New in 0.3.2o: the arena's rank is a score you build from 0. A kill is worth its
      enemy's health, more in a chain and more while you go unhit; a quick, untouched or
      finishing clear adds a bonus. The letters go from C to S+ on each arena's own par.
    - New in 0.3.2o: a new arena HUD. The arena, its time (a thin bar fills to par),
      Naira and keys sit in one strip at the top left, your score and kills under it.
      The rank shows at the top right only when you reach a new one, then fades. A boss
      arena adds its health bar and phases under the counter, Wesker's Uroboros Virus
      shows over his special rings, and the gun's card sits above the health ring. The
      layout is RogueMercenaries\configs\hud.json.
    - New in 0.3.2o: every map has its own picture from the game's menus, on the run's
      map, NEXT ROUTE and a new loading card that shows the next arena while it loads.
    - New in 0.3.2o: the shop before a run's last arena no longer sells REROLL (no reward
      follows that arena).
    - New in 0.3.2o: ORGANIZE: put rounds on the gun that takes them, or the gun on its
      rounds, to load it.
    - New in 0.3.2o: split screen votes on one big map once both players have left the
      shop. No dying sound at a co-op stage change. On a keyboard the Rogue screens show
      the keys to press (R, F, Q, E, the arrows, the mouse), and the ROGUE LOBBY's bar
      moves left and right.
    - New in 0.3.2o: online: the shop sells upgrades, refines and guns, and a reward can
      be a gun; both players' specials play (Wesker's dash and Uroboros, Jill's Twin Fury
      and Perfect Dodge), each with their own charms; the rank is the score here too, and
      the vote for the next arena shows the road so far as a map.
    - New in 0.3.2o: online: Rebecca, Barry, Josh, Excella and the Reunion outfits no
      longer crash the ready lobby; READY before your partner joins still shows them your
      character; the next arena starts for both players; an open Rogue screen holds your
      character still; the stage's intro is skipped; a supply perk's gun comes along.
    - New in 0.3.2o: "online_more_enemies": true in the host's adapter.json brings the
      online maps' other enemies (off by default: only the town Majini is tested on two
      machines).
    - New in 0.3.3: a new look for every Rogue screen: sun-baked panels with slanted
      corners and hazard stripes, tall titles, the cursor's row as an orange slab; a
      screen's rows rise in when it opens and the cursor slides to its row. The mod
      brings its own fonts (Anton, Barlow Condensed), so a Steam Deck shows the same
      letters. Menu icons are badges.
    - New in 0.3.3: the menus show the game's own picture of every item: the shop's
      tiles, rewards, ORGANIZE and its storage, the guns in CREDITS. An element gun
      shows its colour and badge there too.
    - New in 0.3.3: the Samurai Edge has a picture of its own (it showed the M92F's),
      in the game's ORGANIZE too; the flamethrower shows its own everywhere.
    - New in 0.3.3: the arena HUD in the same look: the strip as a slanted slab, the
      score in large figures, a new rank as a badge, the gun's card with its picture.
    - New in 0.3.3: online: the host picks RUN LENGTH in ONLINE CO-OP. An online run is
      that many arenas, with no boss yet, and is complete after its last one; your
      partner's lobby and both HUDs show it (ARENA 3 / 8).
    - New in 0.3.3: online: ORGANIZE sells items for the shared Naira and combines
      herbs, stacks and rounds the way it does offline.
    - New in 0.3.3a: Midnight Wesker plays differently: hold LB, then press RB to dash
      or lunge, R3 to burst, and L3 to turn into Uroboros once the Virus is full.
      Turning spends the Virus. Each move's recharge starts when the move ends, and its
      ring is green while the move plays.
    - New in 0.3.3a: as Uroboros, hold LB and press A, X, B or Y for the lash, the
      javelin, the ground slam and a new tornado. RB surges forward, R3 erupts, and L3
      ends it early, giving the seconds left back as Virus. Attacks in a row hit harder.
      The HUD shows every move with its button.
    - New in 0.3.3a: Wesker's burst shows: a red ring spreads on the floor, his kick
      plays online too, and the screen says how many it knocked down. A card lists his
      moves at a run's first arena.
    - New in 0.3.3a: online: your partner sees Wesker's moves and his Uroboros form.
    - New in 0.3.3a: the character select is a grid of portraits, the skins too, and a
      pick takes you back to the menu. Twelve skins start with better gear; Business
      Sheva has an Uncommon level 2 VZ61 and 80 rounds.
    - New in 0.3.3a: one Reaper an arena at most; extra enemies join by your level; from
      the third arena a big one may break in halfway, and some forks offer a champion
      fight.
    - New in 0.3.3a: ORGANIZE no longer replays its entrance when you pick an item. The
      charms' pictures are made from your own game's pictures when it starts.
    - New in 0.3.3a: enemies leave a fallen player for the one still standing, online,
      in split screen and in champion fights, the Executioner too.
    - New in 0.3.3a: online: CONTINUE ONLINE RUN goes on from the last arena for both
      players, ABANDON SAVED RUN banks a saved one; a TEAM BOX in ORGANIZE holds ammo,
      herbs and grenades either player can take; champion fights stand in for the
      bosses.
    - New in 0.3.3a: online: the next arena is a real vote, and a split vote is drawn at
      random on the loading card; the lobby shows both picks, and perks are bought
      there.
    - New in 0.3.3a: online: the elements work and both screens show their statuses; the
      guest's big heal counts; no elites for now. S.T.A.R.S. Rebecca can start, a map
      change no longer stops halfway, and Wesker keeps his Virus through CONTINUE.
    - New in 0.3.3a: split screen: smaller skill rings, and the vote's draw on the
      loading card.
    - New in 0.3.3b: five new characters, each from a mod you download (links in the
      README): HUNK, Claire, Krauser, Piers and Sherry, and four more skins: Ada's
      Damnation, Chris's Western Gunslinger and RE6, and Sheva's Defence Force. Each has
      its own build, perks, picture, and its name on the HUD.
    - New in 0.3.3b: Krauser's special is his mutated arm: he lunges 8 m through
      everyone in his way for heavy damage, and its kills give arrows. His bow has a
      laser sight, and his supply is a spare quiver.
    - New in 0.3.3b: HUNK's and Josh's cluster grenades throw four more grenades out of
      each blast, which land around it and go off one after another.
    - New in 0.3.3b: every character's HUD is at the bottom right, where Chris's is.
    - New in 0.3.3b: two mod skins over the same outfit each wear their own: HUNK no
      longer turns into RE6 Chris, nor Sherry into Claire. CHARACTERS and SKINS mark
      every mod character and skin with a MOD chip.
    - New in 0.3.3b: online: both players' gun levels work, the guest's headshots give
      rounds back, a reward that does not fit is paid as Naira instead of ending the
      arena, and READY can be taken back in the lobby.
    - New in 0.3.3b: online: elites and mini-bosses, once the host has unlocked them, on
      both screens with their tricks.
    - New in 0.3.3c: STYLE RUN on the menu: six stages of two minutes, no time added,
      enemies until the clock runs out. A gauge from D to S fills with varied kills and
      pays each kill times its letter; a hit drops it a letter. Each stage's rank
      spins a roulette of loot boxes (S+ gives two or three Legendary ones), and you
      keep all the loot. No Credits; your best rank is kept.
    - New in 0.3.3c: DAILY RUN on the menu: one run a day, the same for everyone (the
      day's character, outfit, length and map), one try. Your best is kept and shown in
      RUN RESULTS.
    - New in 0.3.3c: eight named legendary guns, each with a trait of its own: Red9,
      Broken Butterfly, Striker, Killer7, Blacktail, Chicago Typewriter, Longshot and
      Thunderclap. They come mostly after a boss or a champion fight.
    - New in 0.3.3c: with weapon mods in RogueMercenaries\mods (the links and the exact
      files are in the README), the named guns wear the mods' models, and eleven new
      unique guns join, each with stats of its own: Matilda, High Roller, Drake, Pale
      Rider, Muramasa, AWP, SG-09 R, Revelations Handgun, Shorty, M1911 Silenced and the
      Laser Colt. No game gun is changed; without a mod you just have fewer guns.
    - New in 0.3.3c: each boss's arena plays the track the campaign plays for that boss.
    - New in 0.3.3c: the SKINS screen lists a skin's special moves under the tiles, each
      with its buttons or keys and what it does. The Uroboros form's rings show their
      keys on the keyboard.
    - New in 0.3.3c: a mod skin's MOD page names the file to get from the mod's Files
      tab, with its version.
    - New in 0.3.3c: HUNK (RE2 Remake) keeps his SMG rounds from arena to arena, and
      Fairy Tale Sheva her shells.
    - New in 0.3.3c: skins that start with their own gun alone (HUNK, Business, Tribal
      and Fairy Tale Sheva, Warrior Chris, Red Dress Ada, Super Piers) keep guns bought,
      won or from a supply perk; those went at the next arena before.
    - New in 0.3.3c: RE5 Photo Mode works beside Rogue Mercenaries: put its files into
      the game folder as its page says (this dinput8.dll loads its .asi, no other loader
      needed).
    - New in 0.3.3c: the plugins folder holds RogueMercenaries.dll and .asi: if another
      mod's dinput8.dll takes the game folder's place (Enhanced Movement's, the QoL
      fix's, an ASI loader's), it loads Rogue Mercenaries from there. Install Enhanced
      Movement the way its page says, before or after this one.
    - New in 0.3.3d: every cleared arena and every STYLE RUN stage ends on a tally: what
      you did counts up, the points add up (the kill points and bonuses, or the style
      letters' points), and the rank bar fills through C, B, A, S and S+ to your rank.
      Online arenas too. Press to skip it.
    - New in 0.3.3d: CHOOSE A REWARD follows the arena's rank: after an S+ one choice is
      Epic or better (Legendary one time in three) and no gun or Naira is Common, after
      an S one is Rare or better, after an A one Uncommon or better; after a B or a C
      none is Legendary. The title says what your rank gave. Online the rank works on
      the Naira.
    - New in 0.3.3d: STYLE RUN's boxes open on a reel of loot that lands on their best
      reward (only guns you have unlocked on it), and their list reads ALL YOURS with
      Take all: you keep everything in them.
    - New in 0.3.3d: STYLE RUN's gauge is easier to climb: a kill fills half again as
      much, a kind of kill you just used counts three quarters (was half), it drains
      about a third slower, and S+ asks for 150% of the par (was 130%).
    - New in 0.3.3d: STYLE RUN's shop sells no guns and no reroll tokens: its guns come
      from the boxes. The game's own line of text no longer repeats the time under the
      style HUD.
    - New in 0.3.3d: going down as a stage ends no longer kills you as the next one
      starts: you arrive with a revive's share of your health.
    - New in 0.3.3d: Px4, AK-74, Samurai Edge, SIG 556, PSG-1, Dragunov, Hydra, Jail
      Breaker, M500 and Gatling are unlocked on the CREDITS screen, like the other
      guns; the shop and rewards offer them once unlocked (Heavy Metal's shop still
      sells his Gatling).
    - New in 0.3.3d: a boss arena no longer crashes the game as it starts (the DAILY RUN
      stopped there): a boss whose campaign track an arena cannot play gets the battle
      tracks instead.
    - New in 0.3.3e: the named guns from weapon mods show a picture of their own while
      their mod is found, in the rewards, the shop, STYLE RUN's boxes and reel, and your
      inventory: the RE4 VR and REVelations packs' own pictures, and for the other packs
      pictures drawn from their models the way the game draws its own.
    - New in 0.3.3e: the mods folder comes ready for your downloads: a folder for each
      supported mod (Skins\<name>, Weapons\<name>) with a note saying which page and
      which file to get, and HOW TO ADD MODS.txt listing them all. Drop the download
      into its folder as it is: the game unpacks it there when it starts (a .zip only on
      a Steam Deck). A skin's MOD page opens its folder.
    - New in 0.3.3e: two players face twice a solo arena's enemies, half again as many
      at once (was 1.5 and 1.3 times).
    - New in 0.3.3e: Custom, in the mods folder, takes guns of your own made in Blender
      (its README says how); the Tester's TEST WEAPON hands them, and any named gun.
    - New in 0.3.4: when a computer partner falls in a run (Josh's backup Sheva, or a
      stage's own partner), the run goes on: no game over, and your HUD, pickups and
      inventory stay while you stand.
    - New in 0.3.4: Claire's Ultimate II no longer stops the game ("Failed open file"):
      the mod reads its archive without the leftover model it carries.
    - New in 0.3.4a: the Rogue menu's CREDITS screen is now three: SHOP (spend your
      Credits on guns and perks, a tab each kind), STATISTICS (your records, the best
      daily and style runs, your last run) and CREDITS (who made the mod and whose work
      is in it; press a mod to open its page).
    - New in 0.3.4a: DAILY RUN draws the day's perks too: everyone plays the same Style,
      Supply and Support perks that day, listed as TODAY'S PERKS on its screen.
    - New in 0.3.4a: each run you finish keeps a record for the online leaderboards to
      come. Nothing is sent yet; runs on the unlocked package or with developer
      settings stay off the boards.
    - New in 0.3.4b: ONLINE LEADERBOARDS. LEADERBOARDS on the Rogue menu shows today's
      daily, solo runs by length, endless, co-op and style runs: everyone's best and
      your own place. Your finished runs are sent from the menus (see ONLINE
      LEADERBOARDS above); MOD SETTINGS turns it off and changes your name.
    - New in 0.3.4b: the Rogue menu's SHOP shows its tabs above the list, and LB and RB
      (Q and E) move between them there too.
    - New in 0.3.4c: supported mods work when you put the archive in its named folder or
      extract it there yourself. Replaced archives are unpacked again, and that folder
      is preferred when downloads contain same-named files.
    - New in 0.3.4d: the mod opens .rar and .7z downloads itself, on any Windows and on
      a Steam Deck (before, only Windows 11 since its 2023 update could), and a download
      inside another one, or in a folder of its own, is unpacked too.
    - New in 0.3.4d: a skin's MOD screen speaks only of the download in its own folder:
      if it could not be unpacked it says why (a password, a missing part, a damaged
      file) and CHECK AGAIN tries it again. It no longer shows another mod's error.
    - New in 0.3.4e: mods in folders deeper than Windows' path limit (some character
      mods unpack that deep) are found, and so is every mod after them: before, the
      search stopped there and Leon, Wesker, Rebecca Winter, Piers, Sherry and the
      weapon packs said their files were missing.
    - New in 0.3.4e: the end of a run has its own screen: the run's rank, what you did,
      every arena's letter, the credits it banked, a new best, your leaderboard place and
      what the run unlocked. A skips the animation, Y shows every arena, X the boards.
    - New in 0.3.4e: a fix for an Endless run's arena 12 (the Volcano) staying black at
      its end, and for the camera staying on Josh's backup Sheva when she falls (dogs
      included). If either still happens, please send your logs.
    - New in 0.3.4f: "?" stops on the run map. About one layer in four, from the second
      on, has a "?" in place of an arena: a short scene with three choices (Naira, items,
      a pick, a perk or a curse for the rest of the run, something for the next arena,
      or a fight). It takes that arena's place, with no score. 15 of them, in stops.json.
    - New in 0.3.4f: nine perks only a "?" gives, and five curses: Frailty, Dull Blades,
      Empty Pockets, Marked and Shaky Hands. With two players, a stop's choice is a vote.
    - New in 0.3.4g: style missions. In a style stage an ORDER card comes under the
      clock 10 seconds in and every 30 seconds after: 20 seconds to do it (melee kills,
      headshots, a taunt with R3 + L3 after a melee kill, and 14 more). Done, the style
      gauge jumps a letter and pays points, a quarter more for each in a row. The
      stage's end counts them.
    - New in 0.3.4g: style is slightly harder: a kill fills the gauge a little less, the
      same kind again less still, and every rank needs about 9 percent more points.
    - New in 0.3.4g: a headshot is read from where the shot lands: one that kills now
      gives its round back too (Western Gunslinger Chris, Ada), and Killer7 kills on
      every headshot. Excella's injection counts as melee for her build.
    - New in 0.3.4g: the "?" animated: on the map it breathes, its screen flips in, each
      choice shows its chance, and a gamble's result plays out before the next screen.
    - New in 0.3.4g: a stage change still stuck after 30 seconds (a Marathon after
      Uroboros Wesker) saves the run and goes back to the menu: CONTINUE RUN goes on
      from the next arena. Please send your logs if it happens.
    - New in 0.3.4g: MOD SETTINGS has MUSIC: the battle themes in turn, or the
      Mercenaries theme only. The mouse pointer shows in fullscreen too.
    - New in 0.3.4g: Piers wears the Piers Nivans Pack (from the modding forum) over
      Barry: six looks, with his own voice. Super Piers is no longer used. The Chicago
      Typewriter wears the RE4 VR pack's Thompson.
    - New in 0.3.4g: a skin no longer takes another mod's file (RE6 Chris no longer
      turns into Krauser's Chris), and on Sheva's slot (Krauser, Ada, Claire) the
      inventory is clicked where it shows.
    - New in 0.3.4g: maps can have spawn points for big enemies and dogs (the map editor
      marks them), so they start where they can reach you.
    - New in 0.3.4g: the mod's pictures take less memory. Big costume mods on the
      campaign's maps can still run the game out of memory ("ERR08 : Memory overrun").
    - New in 0.3.4h: LEADERBOARDS shows one board at a time: LB and RB change the board,
      Y the period (today, this week, all time), X a character. Each row has the hits
      taken and a Steam mark; the run under the cursor shows at the right, your place
      and the points to the next one under it, and R3 jumps to your row.
    - New in 0.3.4h: A on a board's run opens it: every arena beside your own best, its
      perks and totals. LB and RB go through the board's runs, X hides your best, Y
      pressed twice reports the run.
    - New in 0.3.4h: NAME in MOD SETTINGS is an on-screen keyboard: X deletes, Y puts in
      your Steam name, LT switches the case, START is done, and a real keyboard types
      into it. The first time, a card offers your Steam name for the boards: keep it,
      choose another, or send nothing.
    - New in 0.3.4h: the end of a run says where it landed on its board: your place and
      how many players, up from where you were, a new best, the players around you and
      the points to the next place.
    - New in 0.3.4h: the "?" stops and the style missions really come in a game now:
      0.3.4f and 0.3.4g left their files out.
    - New in 0.3.4h: a run whose last boss falls while the match goes on (the Marathon's
      Uroboros Wesker) ends by itself about 25 seconds later, saved as complete.
    - New in 0.3.4h: KNOWN ISSUES suggests the community's 4GB Patch for "ERR08 : Memory
      overrun".
    - New in 0.3.4i: taking a "?" on the run map opens its scene and its choices; in
      0.3.4h it closed at once and left you on the cleared arena.
    - New in 0.3.5: Jill, Excella and Rebecca hold the flamethrower the right way round;
      its flame went behind or beside them.
    - New in 0.3.5: a kill by your hand, incendiary or flash grenade or proximity bomb
      is yours: it fills the style gauge, scores, counts for your perks and the missions
      (Fire in the Hole, and its own weapon type for Mixed Arsenal).
    - New in 0.3.5: a neck snap from behind is a melee kill from behind (Ghost, Close
      and Personal), and the enemy is no longer thrown off halfway through the move.
    - New in 0.3.5: style missions last 30 seconds, three a stage, and never ask for
      kills with the rocket launcher.
    - New in 0.3.5: Wesker calls the style letters. Each new letter, up or down, he says
      its word (Disappointing, Chriiis, Better, Arrogant, Saturation) and the word
      stamps onto the letter; a quick change cuts him off. The lines are the game's own,
      in RogueMercenaries\sounds\style.
    - New in 0.3.5: Experimental Facility and Worship Area lose five spawn points where
      enemies fell to their deaths before you met them.
    - New in 0.3.6c: Poison staggers the enemy instead of playing the burning animation,
      and a poison kill blows the Majini away. The plain Majini now turn green when
      poisoned; they never took a colour (burning, frozen, poisoned or an elite's).
    - New in 0.3.6c: no more crash a few seconds into a match with "D3DERR_DEVICELOST :
      mpVertexBuffer->Lock" when the graphics driver resets: the game resets its screen
      and goes on.
    - New in 0.3.6c: no more crash as an arena ends at high frame rates (240 fps with
      Enhanced Movement).
    - New in 0.3.6c: the Explosive element, Chain Reaction, volatile elites and cluster
      bomblets (Thunderclap's too) set off the game's own hand grenade explosion, with
      its sound. Online they keep the look alone.
    - New in 0.3.6c: Shock, Arc and the shock flamethrower stun each enemy one of three
      ways for 3 seconds: to its knees, a stagger, or hands over its face.
    - New in 0.3.6c: split screen with player 1 on a controller and player 2 on the
      keyboard: each player's screens between arenas take their own input (they were
      swapped), and the mouse is the keyboard player's.
    - New in 0.3.6c: split screen: a kill is the player's who made it. Field Medic and
      the other kill perks no longer fire for the partner's grenade kills or for a
      barrel nobody shot.
    - New in 0.3.6c: split screen shows the BONUS TIME card on both halves.
    - New in 0.3.6c: online, hosting as S.T.A.R.S. Barry no longer stops the start with
      "could not sync the inventory".
    - New in 0.3.6c: the online lobby names the partner's character from their costume
      (a partner's Chris showed as Leon).
    - New in 0.3.6d: the Rogue soundtracks. Chelas's album Goin' Rogue is in the SHOP's
      MUSIC tab for 150 Credits (Y plays a taste of each song). MOD SETTINGS' MUSIC then
      picks MERCENARIES, BATTLE THEMES, GOIN' ROGUE or EVERYTHING: its songs play in the
      arenas, the boss arenas and the menus, and a card names the song as an arena
      begins. STATISTICS > MUSIC plays the songs you own. An album's shop songs will
      play in every shop with the game's music faded under them; Goin' Rogue has none
      yet.
    - New in 0.3.6d: an upgrade in the shop lists what it changes, now -> after (damage,
      rounds, reload, fire rate, piercing...), and the numbers tick over when you buy
      it. A refine's new bonus is a secret until you buy or take it: a card reveals it.
    - New in 0.3.6d: prices that make sense: a First Aid Spray costs 5000, more than a
      Mixed Herb (4000). The eggs, the Herb (G+G) and the grenade launcher's other
      rounds sell for half their worth (they sold for nothing), and item names lost a
      stray 0.
    - New in 0.3.6d: ORGANIZE: pick a stored item, then press a cell: it goes there,
      mixes with the herb there, loads its gun, stacks, or swaps places with what was
      there.
    - New in 0.3.6d: in solo and split-screen runs a unique gun comes beside its base
      gun instead of replacing it (the M92F and the Red9 together), each with its own
      level, rounds and picture. With the RE4 VR pack the Red9 looks like the Red9, and
      its pierce staggers the enemy behind.
    - New in 0.3.6d: two players on one costume slot (Piers with Barry) each wear their
      own look, online and in split screen, where SKINS now lets player 2 take Piers.
      Each player's ring and inventory tab show their own name, and the rings of Barry,
      Josh, Excella, Rebecca and Piers name them.
    - New in 0.3.6d: MrPatriot's portraits for 28 costume mods' skins in SKINS and
      CHARACTERS. Skin pictures take a quarter of the memory they did.
    - New in 0.3.6d: picking a character no longer closes the Rogue menu, and SKINS
      opens without a pause.
    - New in 0.3.6d: MOD SETTINGS > TOP RIGHT TEXT: the "Play menu or F7" line ALWAYS,
      MENUS ONLY (the default: off while your character is on screen) or HIDDEN.
    - New in 0.3.6d: online, BROWSE HOSTS shows each host's arena, character and ping,
      and QUICK JOIN takes the closest. The partner's own pick shows in the lobby and in
      the arena, their mod outfit too if you have the mod (it showed as the costume's
      own character).
    - New in 0.3.6d: online runs go to campaign areas too (Civilian Checkpoint, The
      Bridge, Shanty Town, Engine Room and five more), loaded on both machines.
    - New in 0.3.6d: three crashes fixed: the arena after selling the gun in your hands
      in the shop, Majini on Village (Campaign), and Wesker's Majini on the Hangar.
    - New in 0.3.6e: one song at a time in the menus. After a run one of the album's
      songs plays through the stage screen, the Rogue menu and the title menu, with the
      game's menu music faded under it, and carries on without restarting until the
      next arena begins (two songs played at once). A shop song, a taste or the jukebox
      pauses it, and it comes back where it was. MUSIC on MERCENARIES or BATTLE THEMES
      keeps the game's own menu music.
    - New in 0.3.6e: STATISTICS > MUSIC (the jukebox) and the SHOP's Y taste make sound
      again, and a shop song no longer starts over and over.
    - New in 0.3.6e: the card as an arena begins shows the album's cover, the song's
      name big, then the album and its composer.
    - New in 0.3.6e: a boss arena on an album with no boss song plays the album's battle
      songs, and an album's songs for a character join the battle songs in that
      character's runs.
    - New in 0.3.6e: Goin' Rogue has a third song, Patrols Reaper, and each song has its
      places: Breaking In and Patrols Reaper take turns in the arenas and the menus,
      Breaking In and Granade Burst Tech in the boss arenas, and Patrols Reaper is its
      shop song.
    - New in 0.3.6f: the MUSIC screen: the View button (M on the keyboard) opens it from
      any Rogue screen, the run's SHOP and map too, and MOD SETTINGS' MUSIC opens it as
      well. A cover for MERCENARIES THEME, BATTLE THEMES and each album: A switches one
      on or off (several on take turns at random, never one three times running) or buys
      a locked album and puts it on; X plays a taste of each song; Y lists an album's
      songs to play (the jukebox, moved from STATISTICS).
    - New in 0.3.6f: Ascension: beating Uroboros Wesker opens 15 levels at the top of
      RUN LENGTH. Each adds a debuff to the ones before it (less Naira, a weaker heal,
      elites from the first arena, a dearer shop... up to a start with no Naira) and
      pays 10% more Credits; a 12-arena run won at the highest level open opens the
      next. CHARACTERS shows the highest level each character won, and the leaderboards
      count a level's score 10% more a level, with an ASC column and X to show one
      character's runs. Online co-op plays at the host's level.
    - New in 0.3.6f: the album's shop song carries on from the SHOP onto the run's map,
      the "?" stops and their picks, until the next arena loads (the battle music came
      back on the map). Online it plays on through the vote and the wait for your
      partner.
    - New in 0.3.6f: Goin' Rogue has six songs: Comercial Break (its shop song),
      Morpholical Ascense and Self-devouring Bio-Weapon join it. Three more albums in
      the closed betas: Resident Evil (8 songs, Wesker's Theme in Wesker's runs),
      Resident Evil 2 (8 songs, Ada's Theme in Ada's runs) and Resident Evil 3: Nemesis
      (9 songs).
    - New in 0.3.6f: every map has its picture on NEXT ROUTE and the loading card: the
      Caves (it showed a dark wall with the HUD in it), Savanna, Train Station and
      Desperate Escape.
    - New in 0.3.6f: a "?" stop's choice that turns into a fight (Elite Ambush's Hide
      and wait) shows its result and the luck bar on the fight's loading card; it went
      straight into the fight. In split screen a vote onto a "?" stop no longer leaves
      the loading card over the stop's screen.
    - New in 0.3.6f: Hand Cannon gives S.T.A.R.S. and RE4 Wesker a magnum they can hold,
      the Lightning Hawk (they got none), and RE4 Wesker's own Lightning Hawk turns
      epic.
    - New in 0.3.6f: a character's trait (Claire's Biker Charge, Krauser's arm, Wesker's
      Perfection...) comes only when the Style slot holds it; it came on top of any
      other Style perk. The pause stops every ability: recharges, forms, streaks,
      missions and the BONUS TIME card wait while the game is paused.
    - New in 0.3.6f: no more crash as a run ends (a style run's last stage timing out,
      the final boss) while an album or a battle theme plays.
    - New in 0.3.6f: a BONUS TIME card pays its Naira the moment it is done (it paid
      only at the arena's clear).
    - New in 0.3.6g: the game's pause screen (START, Esc) has one more row, ROGUE: RUN,
      and F7 in an arena opens the same RUN card: MOVE ME puts you on the nearest spawn
      point with no enemy on it; END THIS ARENA opens after a minute with no kill and
      ends the arena (the kills pay, no clear bonus, a C); SAVE AND LEAVE keeps the run
      for CONTINUE RUN; ABANDON RUN (hold A) ends the run; MAKE A BUG REPORT; your guns
      and bonuses. Online its rows are locked.
    - New in 0.3.6g: STUCK?: 90 seconds with enemies left and nothing happening (2
      minutes with a boss nobody hits) bring a card at the bottom: hold Y (F) to be
      moved, hold X (R) to end the arena. It goes after 10 seconds or as soon as
      anything moves. Not online and not on style stages.
    - New in 0.3.6g: a quit or a crash keeps the run wherever it happens, from the first
      arena on and on every screen between two arenas (results, reward, SHOP, map, a "?"
      stop): CONTINUE RUN goes back to that arena, or to the screen you left with the
      same offers.
    - New in 0.3.6g: MOD SETTINGS > MAKE A BUG REPORT puts your logs, settings and
      progress in one file, rogue-mercenaries-bug-report.zip, and opens its folder: send
      that file with your report.
    - New in 0.3.6g: F7 at the game's menus opens the Rogue menu on the Play menu. With
      the game in Japanese, Chinese or Russian it still opens the old F7 window.
    - New in 0.3.6g: the menus' last old screens in the menus' look: values with arrows
      (< LARGE >, left and right or a click change them), a card that asks first before
      ABANDON, before START RUN over a saved run and before today's DAILY, SELL in
      ORGANIZE a short hold (a tap does not sell) with its messages in a strip above the
      buttons, a small tag at the top right, and in the arena the boss tags, last-enemy
      markers, YOUR MOVES and Uroboros' form, bigger with MENU TEXT.
    - New in 0.3.6g: STATISTICS in sections (RUNS, KILLS, BOSSES, CHARACTERS, RECORDS,
      LAST RUN) with big numbers. Waiting screens (online, split screen's WAITING FOR
      PLAYER 2) show a turning ring and the time waited.
    - New in 0.3.6g: split screen with two controllers: PLAYER 1 or PLAYER 2 opens one
      CHARACTERS screen where both pick at once, each with their own cursor (orange and
      blue), skins and READY. The route vote has a much bigger map and each player's
      choice under it.
    - New in 0.3.6g: the triggers, stick clicks and START show as the pad's own buttons
      (leaderboards, the moves cards), and help text wraps evenly at every MENU TEXT
      size.
    - New in 0.3.6g: a Supply perk that hands over a gun gives every skin one it can
      hold, and the PERKS and SHOP rows name it: Hand Cannon gives Midnight Wesker an S
      and W M500, S.T.A.R.S. Wesker a Lightning Hawk and RE4 Wesker his own Lightning
      Hawk made Epic, 6 magnum rounds each; Shotgun Licence gives Western Gunslinger
      Chris an M93R and 30 handgun rounds, Rapid Response gives Classic Jill an Ithaca
      M37 and 12 shells (both got nothing). The first arena shows what came for 4
      seconds.
    - New in 0.3.6g: every skin's description reads as plain sentences (thanks for the
      report). Barry's skin gives half again as much health (Health x1.5), and HUNK's
      refill is a 1 in 4 chance on each kill.
    - New in 0.3.6g: an arena no longer waits for enemies the game keeps refusing to
      place: after six refusals in 30 seconds they count as killed and a message says
      so.
    - New in 0.3.6h: skins start with their own guns, never the gun of the outfit they
      are built on (thanks for the report): Asia Sherry starts with her Px4,
      Degeneration Claire with her M92F, Agent Ada with her Px4 alone, Western
      Gunslinger Chris with his M92F and M29 (no M3), Defence Force Sheva with her M92F
      and AK-74 (no VZ61), and Darkside Chronicles Leon with the 50 rounds his text
      gives, not 100.
    - New in 0.3.7: the public release of the closed betas 0.3.6a to 0.3.6h (their notes
      here); nothing else changed since 0.3.6h.
    - New in 0.3.7a: B (Esc on the keyboard, or the right mouse button) goes back from
      MUSIC and an album's songs over the shop between arenas: before, only M (View on a
      pad) left them (thanks for the report).
    - New in 0.3.7a: MrPatriot's cleaner cut of Claire's Ultimate I and II portraits.
    - New in 0.3.7b (a tester build): online bosses. Arena 4 is the Uroboros (later also
      U-8 or Popokarimu) and arena 8 Uroboros Mkono, fought by both of you on the boss's
      own stage, with the boss bar on both screens. The other bosses are still champion
      fights.
    - New in 0.3.7b: online "?" stops. Each of you votes on the stop's choices and a
      split vote is drawn at random; what the stop gives goes to each of you, and its
      Naira once.
    - New in 0.3.7b: the RUN card online (START > ROGUE: RUN, or F7): MOVE ME moves only
      you; END THIS ARENA and SAVE AND LEAVE ask your partner, who holds A to agree.
      STUCK? shows on both screens.
    - New in 0.3.7b: the host's TEST BUILD row in ONLINE CO-OP turns the online bosses,
      more enemy types and champion fights on or off.
    - New in 0.3.7b: a tester build sends each online session's logs, and a crash's, by
      itself and shows LOGS SENT with a short code to give with your report; MOD
      SETTINGS > SEND LOGS turns it off. ONLINE CO-OP > TESTS lists what to try: mark
      each WORKED, DIDN'T or NOT TRIED.
    - New in 0.3.7c: after beating Uroboros Wesker, FINISH takes you to the run's end
      again. It stood on the Volcano's boulder until you closed the game, and the dead
      Wesker could still grab or kill you after FINISH (thanks for the report).
    - New in 0.3.7c: the public release of 0.3.7b's online "?" stops and the online RUN
      card (MOVE ME, END THIS ARENA and SAVE AND LEAVE with your partner's agreement,
      STUCK? on both screens). Online bosses, the TEST BUILD row, TESTS and the logs
      sent by themselves stay in tester builds.
    - New in 0.3.7d (a tester build): an online start that splits an ammo stack in two
      (Sheva BSAA with Close Support, HUNK RE2R, Wesker Midnight) stopped about 2 s
      into arena 1 with "Host inventory could not be applied" or "Guest inventory
      refused". It now begins on both screens.
    - New in 0.3.7d: when an online start does stop, the message says which side
      stopped it (the host or the guest) instead of "timed out", and the logs a
      session sends say who hosted, so both sides' logs are read together.
    - New in 0.3.7e (a tester build): online starts no longer stop at arena 1 when a bag
      differs between the two PCs: the host's copy wins and one line says what changed
      ("Your Longbow: 35 -> 1, as the host has it.").
    - New in 0.3.7e: when the connection drops from arena 2 on, both games go back to
      ONLINE CO-OP by themselves and the partner's A rejoins the same run (REJOIN);
      CONTINUE ONLINE RUN after closing the game does the same.
    - New in 0.3.7e: BROWSE HOSTS lists each host's arena picture, portrait, name,
      character and outfit, run, arena and ping, with the highlighted host's perks
      beside it; QUICK JOIN shows the host it picked for 2 seconds (B leaves). The lobby
      puts both portraits face to face, counts how long the host has waited, plays a
      sound when the partner joins and readies, and says MODEL MISSING when the partner
      wears a mod skin you don't have.
    - New in 0.3.7e: online, a mod skin (HUNK RE2R and the rest) shows on both screens
      from arena 1, not as the outfit it is built on, and picked-up ammo is for your own
      guns, not that outfit's.
    - New in 0.3.7e: more enemy types online for every host, not only tester builds:
      Executioners, Chainsaw Majini, the other big ones and elites, and the Village,
      Ancient Village, Worship Area and Power Station on the routes.
    - New in 0.3.7e (tester builds): the online bosses add Jill at arena 8 beside
      Uroboros Mkono.
    - New in 0.3.7e: online fixes from the testers' logs: the partner's copy of an elite
      shows its health, not an empty bar; the TEAM BOX gives back what it took (Flash
      Rounds no longer "There is no room"); an enemy's kill move on one player no longer
      leaves both screens on that player's camera; a "?" stop right after a clear no
      longer stops the run; a player without the mod can't join.
    - New in 0.3.7e: tester builds show a strip at the top of online arenas naming the
      step to try (hold LB and press Y if it worked, X if it didn't), and the shop's
      TESTS tab lists the steps just played. MOD SETTINGS > TEST GUIDE turns the strip
      off.
    - New in 0.3.7e: Goin' Rogue has eight songs: Open Fire plays in the menus and
      Confort Shoppe joins Comercial Break in the shops; Patrols Reaper is an arena song.
    - New in 0.3.7f (a tester build): the daily run wears the day's outfit. A mod skin
      picked in CHARACTERS (Leon over Chris) stayed on while the daily's first arena
      loaded, so the day's Chris came out as Leon; CONTINUE RUN now shows the run's own
      character (thanks for the report).
    - New in 0.3.7f: character skills. Every character has a skill on LB+RB that charges
      as you play (by time, kills, style kills, a streak or the hits you take, as the
      character goes); its ring says how far along it is, then READY. A skin's own special
      moves to LB+R3. The shop's UPGRADES make a skill charge faster, then hit harder.
    - New in 0.3.7f: Midnight Wesker's Uroboros form has more punch: big hits shake the
      screen, flash and throw the bodies, he speaks as he turns and as it ends, the arm
      dance (Y, at CHAIN x3) and a leap (RB) join his moves, each kill adds half a second
      (up to 40), and his damage grows in later arenas. His moves show while LB is held.
      MOD SETTINGS > HIT SHAKE turns the shake and flashes off.
    - New in 0.3.7f: supply crates. Run dry in a boss arena (every gun empty, no rounds
      left for any of them) and a crate drops nearby, marked in gold with its distance:
      break it and stand still for 3 seconds to get rounds for one of your guns. Supply
      Line, a rare perk from the "?" stops, brings them to every arena. Not online yet.
    - New in 0.3.7f: Chela's Dream, a new "?" stop after the first boss: survive 60
      seconds of Reapers in The Mines, three at once (or 30 seconds, two at once), for
      12,000 Naira (6,000) and a big pay for each one you kill. Falling ends the run.
      Not online.
    - New in 0.3.7f: co-op arenas (split screen and online) have 2.5 times the enemies
      (was 2) and 1.8 times as many at once (was 1.5).
    - New in 0.3.7f: the Season Shop. Runs on the leaderboards pay BOUNTY, spent in the
      SHOP's new SEASON tab on name plates, titles, badges, colours and albums; WARDROBE
      wears them, and your look shows on the leaderboards, the lobby, BROWSE HOSTS and
      the run's end. MOD SETTINGS shows your SEASON TAG and links Steam (STEAM LINK);
      CREDITS lists SUPPORTERS. The Winter season is a test until the public release:
      what it pays and sells is cleared then.
    - New in 0.3.7f: ACHIEVEMENTS, under STATISTICS: career counts in five tiers that pay
      Credits, feats, secrets, five for each character and the unlocks. Each one earned
      shows a card at the top of the screen, again at the stage clear, and a chip at the
      run's end. A pins up to three to your profile, Y wears a title or badge. The
      unlocked package lists them and earns none. The leaderboard ones, the Winter
      event and the ACHIEVEMENTS board come once the server has them.
    - New in 0.3.7f: after a crash the mod keeps a small crash file beside its log, and
      the next start's crash report (tester builds) or MOD SETTINGS > SEND LOGS NOW sends
      it along, with your Windows user name blanked out.
    - New in 0.3.7f: the ZIP has a modinfo.ini, so Fluffy Mod Manager installs it as it
      is; installing by hand, it does nothing.
    - New in 0.3.8: the main menu's SHOP is one screen of tabs: GUNS, PERKS, MUSIC,
      SEASON and WARDROBE (LB/RB the tab, LT/RT the filter, the mouse too). Squares with
      a line of data each (a gun's power, rounds and fire rate), the focused one
      described at the side; A buys at once, then equips a perk; Y takes a closer look;
      X pins a Credits goal whose bar shows at the run's end. The main menu's PERKS
      opens its PERKS tab, the character you play first. The shop between arenas shows
      the same bars on its guns.
    - New in 0.3.8: the Season Shop reworked: three contracts a week (easy, medium,
      hard), gun finishes (Gold, Chrome, Night Ops, Arctic camo; the M92F and the knife
      now, the L.Hawk and AK-74 from 1 February) painted on your own guns in a FINISHES
      tab and worn from the WARDROBE, one a gun; items framed in their rarity, NEW on
      the latest, Y shows one large. The Winter season runs to 1 March and keeps the
      BOUNTY and items earned in the tester builds.
    - New in 0.3.8: achievements give looks: titles in their metal, name plates and
      picture banners, badges and picture emblems, name colours (the leaderboard
      achievements' looks come once the server hands them out). The WARDROBE wears them
      (Y on an ACHIEVEMENTS row wears all of its looks); platinum ones shine. Your look
      shows in the lobby, BROWSE HOSTS, your partner's HUD, the online loading card and
      the run's end.
    - New in 0.3.8: the ACHIEVEMENTS list shows each row in its metal (bronze, silver,
      gold, platinum), CAREER's five tiers as diamonds, and NEW and PINNED marks. The
      leaderboard achievements (LADDER), the Winter event and the ACHIEVEMENTS board are
      live.
    - New in 0.3.8: The Bounty Board's contract shows on the HUD while it runs (what it
      asks, what it pays, your melee count or UNTOUCHED SO FAR), and the stage's end
      says CONTRACT DONE with its pay or CONTRACT FAILED. An arena ended from the RUN
      card no longer meets a no-hit contract (thanks for the report).
    - New in 0.3.8: menu songs play in the menus again: an album's menu song stopped a
      second in, every time. Goin' Rogue has ten songs (Mutated Horizon in the arenas,
      Death Club Lazarus in Piers's runs) and credits its composer as Stanley Cooper.
    - New in 0.3.8: fewer out-of-memory crashes. The mod's coloured flamethrower streams
      and Plague's cloud load only in arenas where one of your guns shows them (from the
      arena after you get it): an ERR08 "Memory overrun" on a stage's first frame with a
      big costume mod (RE6 Chris). On the Steam Deck and with the 4GB Patch the game's
      resource heap is bigger, against "inflate: -2" crashes as the next arena loads
      (thanks for the reports).
    - New in 0.3.8: fixes from your reports: Sherry's G-Virus (and every cheat death)
      gets her up with half her health every time; a rocket launcher fired to end an
      arena comes back loaded; a Reaper left at zero health no longer comes back
      invisible and holds the arena at one left; dogs that fall through the floor are
      moved back, or finished; split screen's player 2 gets the moves borrowed from a
      boss (Battle Suit Jill's Twin Fury); the Gatling Majini champion holds its
      gatling; ACHIEVEMENTS shows mod characters' own pictures (HUNK had Chris's).
    - New in 0.3.8: guns can't be handed to your partner in a run (a given gun lost its
      rarity and upgrades); ammo, herbs, sprays and grenades still can. Online, a player
      down when the arena changes no longer stops the run.
    - New in 0.3.8: MOD SETTINGS says RUNNING for Enhanced Movement 4.0 with its moves
      (it said MOVES MISSING).
    - New in 0.3.8a: the taunt (click both sticks, L3 + R3) works with Piers, Midnight
      Wesker and every character whose move sits on LB + R3 or LB + L3; those moves
      still go off with LB held first.
    - New in 0.3.8a: split screen's CHARACTERS screen: either player's B leaves it, and
      with only one controller it moves both players in turn (X switches), so a lone pad
      is never stuck as player 2.
    - New in 0.3.8b: the ACHIEVEMENTS screen is squares four across, a medal and its
      name in each, with the focused one's card at the right: CAREER's five tiers, each
      character's mastery, what it gives, when you earned it and how rare it is. Nothing
      runs past its box at any MENU TEXT size. STATISTICS gives achievements a row of
      their own and keeps three rows after a run; a long description on the SHOP's tabs
      pages with LT/RT.
    - New in 0.3.8b: three new "?" stops. Irving's Loan: 10,000 Naira now (or 5,000),
      15,000 (or 7,500) taken at the shop three arenas later; short of it, he takes
      every Naira and his men break into your next two arenas. The Quartermaster's Bet:
      no ammo drops in the next arena and every round you keep pays 40 Naira at its
      clear (100 with no herbs either). Wesker's Test: the next arena with your guns put
      away, the knife and a flash grenade every 15 s, for a new perk, Wesker's Approval
      (a melee kill reloads the gun in your hands); or handguns only for 8,000 Naira.
      Not online.
    - New in 0.3.8b: your character taunts as an arena is won, then the stage clear
      opens and its tally counts up. Ended from the RUN card, the screen opens at once
      as before.
    - New in 0.3.8b: a gun finish (the Gold M92F) that did not show on the gun on some
      PCs is loaded by the mod when the game has not, a few seconds into the arena.
    - New in 0.3.8b: a new album, Resident Evil Code: Veronica X (12 songs, 350 Credits
      in the SHOP's MUSIC tab): arena, boss, shop and menu songs, The Opening in
      Claire's runs and Awesome Powers in Wesker's. Sherry's Monitor portrait is a new
      cut.
    - New in 0.3.8c: PERKS is a screen of its own again: your STYLE, SUPPLY and SUPPORT
      slots and your skin's build as cards, each saying what it does in a line. A on a
      slot lists its perks (the ones you own first, then the ones to buy, cheapest
      first): A wears one, takes the worn one off, or buys and wears it in one press.
      An empty slot says EMPTY and PERKS opens on it; NEW marks a perk you have not
      looked at yet. The Rogue menu's PERKS row names the three you wear, and the SHOP's
      perk slots, split screen and the online lobby open the same screen.
    - New in 0.3.8d: new enemies in offline runs. From arena 2 a Majini's head can burst
      into a plaga (Cephalo first, then Duvalia, Kipepeo and Bui Kichwa deeper in), and
      named Majini come: the Shield Majini, the Bomber (its death blows up near you),
      the bigger, slower Brute, the fast Runner and the Leech (its hits on you heal it).
      The Town maps get Kijuju Town's own Majini looks, deeper break-ins can be the
      Nightmare Executioner or a Giant Majini, and Spencer Mansion can field the
      Executioner. A kind you meet for the first time says NEW, with how it fights.
    - New in 0.3.8d: champions grow with the run and carry a title (THE BUTCHER, THE
      WARDEN...). A champion route is a champion boss: its title and affixes under its
      bar, at each chunk of its health it calls its adds and stands 4 s INVULNERABLE,
      and under a third it turns ENRAGED and faster. Ascension 6 and up adds Licker
      packs, BOW elites and the mods folder's heavyweights; 11 and up a heavyweight in
      every arena.
    - New in 0.3.8d: enemy mods. Nine enemy mods from Nexus (Nemesis, the Regenerator,
      Verdugo, Garrador, Lisa Trevor, William Birkin, Dr. Salvador, the Requiem Licker,
      the Shrieker) each have a folder in mods\Enemies: drop the download in and it
      fights as an enemy of its own in some arenas, wearing the mod only there, its
      maker named on its banner and at the run's end. MOD SETTINGS says how many it
      found. Online runs keep the enemies as they were.
    - New in 0.3.8d: two new "?" stops. The Signal Flare: hold its ring on the Missile
      Area for 45 s (the clock waits while nobody stands in it) for a crate's pick of
      three; or throw it, and the crate lands in your next arena with an elite on guard;
      or keep it, and your next arena's first Majini are blinded for 5 s. The
      Executioner's Promise: he cannot be hurt while his 12 men stand, then one hit
      kills him (9,000 Naira and an Epic pick); or fight him alone at twice his health
      for 45 Credits and a Legendary pick; or slip away and he breaks into your next
      arena. Not online.
    - New in 0.3.8d: your own animation edits. Put a motion list you changed (an .lmt
      from the RE5 Animation Workbench) in mods\Motions\<a name>: the game keeps only
      the bytes you changed, in a small .rmedit file you can share, and in a run the
      costume it was made from plays your edit. mods\Motions\README.txt says how.
    - New in 0.3.8d: CREDITS thanks every weapon-pack maker whose work is inside: kreed,
      doguin23, Sumintomoto, verdugo7 and Izacky joined the others.
    - New in 0.3.8d: fixes from your reports. A graphics card that runs out of memory as
      a stage loads (ERR08 "Memory overrun") gets its graphics reset, as after
      alt-tabbing, and the game goes on; selling the gun in your hands in the shop no
      longer crashes as the next arena loads. In split screen player 2 keeps their
      costume's own melee (Claire, Piers's Custom Melee) whoever player 1 plays, and a
      "?" choice that gives a pick (the bench's free refine, a gun for a First Aid
      Spray) shows each player the pick instead of a map whose stage never loaded.
    - New in 0.3.8e: Battle Suit Jill's Twin Fury is four moves, each with its own
      button, charge and ring at the bottom left. The Spin (LB+RB, Q) fills a pip every
      5 kills; at four she turns a full circle firing all around. The Sweep (LB+R3, X)
      comes every 20 s, each kill 1 s sooner. The Slide (LB+L3, C) holds two charges,
      each back 12 s after it, full again every arena. The Stream (LB+A, 1) fires
      straight ahead for two of the Spin's pips. The bullets leave her two SMGs' barrels
      and hit where they point, the enemies they hit reel, the stick turns her, hits
      still hurt but nothing stops a move or holds her in a grab, and her own gun comes
      back loaded. Online the moves still hit as before, without the bullets.
    - New in 0.3.8e: four new run-only perks from MrPatriot's ideas, given at "?" stops:
      Lazy Killer (kills up to 6 s apart keep your chain), The Merchant (selling pays
      three quarters of the shop's price instead of half, in the ITEM BOX too), Dog
      Whisperer (half again the damage on dogs, Bui Kichwa and Kipepeo) and Unionized
      (half again the damage on bosses and champions). Online only Dog Whisperer and
      Unionized come up.
    - New in 0.3.8e: the daily run's countdown. The main menu's DAILY row says ENDS IN
      8H 54M (NEXT IN once you've played today's) and NEW until you open it that day;
      the DAILY screen shows it too, with a TOMORROW row (tomorrow's character and
      length) once you've played, and a daily run's end says when the next one comes.
    - New in 0.3.8e: your health in the run's shop: HEALTH, a bar and the percent at the
      top of every tab. The heal's square says YOU 62% and its panel what it gives and
      what is lost past full; at full health the heal can't be bought. A "?" choice that
      heals or hurts shows the bar and how much. In split screen and online each player
      sees their own.
    - New in 0.3.8e: the chest card: what a chest gives shows as a card at the top
      middle (the gun's picture in its rarity's colour, the item, a refine, the Naira,
      the keys left) with the menus' click. A chest with no key shows LOCKED, and a key
      found, a melee kill's stat gain and a supply crate's rounds show as cards too.
    - New in 0.3.8e: dogs and the big ones (chainsaw and Gatling Majini, big Majini,
      Executioners, break-ins, a route's champion) come only from where they can walk to
      you, never from outside the walls where Majini climb in, and a dog stuck behind a
      fence for 10 s is brought in. A Bui Kichwa killed mid-leap no longer staggers you.
      The WARDROBE's BACKGROUNDS list your BANNERS before the PLATES (NO BANNER YET with
      none), and the SHOP's strip says BANNER while you wear one.
    - New in 0.3.8e: the achievement looks you wear in the WARDROBE (title, banner,
      badge, emblem, colour) show on your rows of the LEADERBOARDS, over the season item
      in the same slot.
    - New in 0.3.8e: fixes from your reports. With the 4GB Patch or on the Steam Deck
      the game's memory for loaded files really grows to 360 MB (it stayed 210 MB):
      Midnight Wesker with the Uroboros Virus no longer closes the game as Drilling
      Facilities or Last Platform loads, and a run saved there carries on.
    - New in 0.3.9: Battle Suit Jill's Twin Fury after its first playtest. The Stream
      moved to V and LB+B: 1 to 4 are your inventory slots again, and A taps (reload,
      the quick turn) are the game's at once, as are a move's other buttons pressed
      without LB. The Spin turns three times (about 7 s), the mod's flash where her
      bullets land is gone (the shake stays; HIT SHAKE turns it off), and a move's end
      reloads her gun from the rounds you carry, as the game's reload does (it filled
      the magazine for free).
    - New in 0.3.9: a plate or banner you wear runs the whole PLAYER column on the
      LEADERBOARDS, the same length on every row, with STEAM (when linked) and YOU on
      it; a title under a short name keeps clear of them. A run's card and the
      WARDROBE's ON THE BOARDS preview show it the same way.
    - New in 0.3.9a: Battle Suit Jill's Twin Fury hurts bosses: each move's bullets take
      the boss's health while they hit it, up to a share per use (the Spin a fifth, the
      Sweep and the Stream a twelfth, the Slide a sixteenth). The Slide goes straight on
      where you were running or reloading, no longer turned by the stick.
    - New in 0.3.9a: the Majini in Kijuju's town clothes (Public Assembly, The Bridge
      and the other Town maps) spawn whole and fight like the others: none without legs,
      standing in a T-pose.
    - New in 0.3.9b: fixed a crash at start-up, before the menu, that some PCs had in
      0.3.9 and 0.3.9a (most likely with an antivirus that looks into the game). A
      memory check that runs as the game starts now waits such a moment out.
    - New in 0.3.9b: a skin put over a costume that starts with another gun holds its
      pistol as a pistol from the run's start: Assignment Ada no longer draws her M92F
      like a bow, and Ultimate Claire no longer grips hers like an MP5.
    - New in 0.3.9b: a kill that refills your gun (HUNK's Fourth Survivor, Sheva's
      Scavenger and the like) shows a card: whose refill it is, KILL REFILL, the gun's
      picture and the rounds you got. Online runs have no kill refills.
    - New in 0.3.9b: Thunderclap keeps its own picture whatever rounds it holds, with
      the loaded round's shell in its corner; a Grenade Launcher with an element keeps
      its colours and badge on any rounds too.
    - New in 0.3.9c: four new arenas from Desperate Escape, after MrPatriot's and Mew's
      suggestions: the Loading Yard, the Burning Yard, The Gorge and the Floodlight
      Yard, solo, split screen and online. Each is one yard of a long area: walk out and
      LEAVING THE YARD counts 3 seconds, then you are back where you last stood in it.
      THE BUTCHER is at home at the Floodlight Yard.
    - New in 0.3.9c: two new arenas from Lost in Nightmares: the Estate Hall (the
      mansion's great hall, both floors, its doors shut) and The Sewers, their spiked
      presses out of the way. In offline runs the Executioner with the anchor fights
      there (THE HANGMAN, at home in The Sewers), and his grab can be broken alone:
      press A (F) fast while he holds you (BREAK FREE and a bar) and you are out for
      half of your full health; too slow and he kills, as before.
    - New in 0.3.9c: a new map comes first and wears a gold NEW on the run map until you
      win there. No map comes twice in a run before every other one has come, and the
      last run's maps come last.
    - New in 0.3.9c: night and fog. An arena under an open sky (Public Assembly,
      Village, Shanty Town, The Port, the Ship Decks and others) is now and then fought
      at night or in thick fog: the run map and the route say NIGHT or FOG. Solo, split
      screen and online; boss arenas and "?" stops keep their own light. Too dark or too
      thick somewhere? Tell us which map.
    - New in 0.3.9c: Bonus Time on every map. Each campaign map has two hourglasses from
      the start, somewhere new each time, and each boss arena one near your start;
      within 15 m a gold HOURGLASS sign says how far. In a boss arena the card is one of
      four for a boss: Pour It On, Untouchable, Mixed Arsenal or Show Off. The stage's
      end has a BONUS TIME row (done, missed, what they paid), and Hourglass Hunter is
      an achievement for a card done on ten different maps. Solo and split screen;
      online follows.
    - New in 0.3.9c: Project Bingo (RE4 Enemies) by Cixon64, Toukii and iZacky fights in
      offline runs when you have its download in mods\Enemies\Project Bingo (see OTHER
      RE5 MODS): Los Iluminados, an arena of Zealots with a Leader now and then, which
      pays half as much again; the Bella Sisters, both breaking in halfway; and El
      Gigante, a hard boss of arena 4 in the Village (shoot him down to his knees, climb
      him and cut: a quarter of his health each time, three at most).
    - New in 0.3.9c: fixes from your reports. Wesker's Test gives you back the same guns
      you handed over (they came back plain: Thunderclap as a normal Grenade Launcher).
      The Majini in Kijuju's town clothes really fight now: they still stood in a
      T-pose, as the game only ever used them as bystanders.
    - New in 0.3.9c: a rare crash to the desktop in the middle of a run is fixed. An
      Endless run you continue after starting the game again keeps its mix of enemies
      and big ones (the arenas past its next boss had only their own). Enemies in the
      Caves come from new spots around you.
    - New in 0.3.9d: NIGHTMARES. Every boss arena offers two bosses, on two big posters
      (Y shows the whole run map). Once you have won a boss arena, one of its two is the
      NIGHTMARE (red, a skull): Jill with a violet clone, two Popokarimu, U-8 with
      Lickers in the dome, Aheri with an armed crew on the deck, Uroboros Wesker
      transformed from the start, or the Uroboros and Uroboros Mkono with a mutator
      (Swift, Burning, Vampiric, Escort, Last Stand, Hunter). A Nightmare beaten pays an
      Epic-or-better reward, half again the Naira, a key and a pick of three run perks,
      and each has its achievement. Solo and split screen.
    - New in 0.3.9d: four new arenas from Chapter 3, after MrPatriot's suggestions: the
      Stilt Village and the Palisade Village in the marsh, the Oil Refinery and the Oil
      Field Dock. In the Stilt Village Majini climb up out of the water; the Refinery's
      pipes stay cold and no more than nine fight there at once; the Dock's gate is open
      from the start. THE GIANT, THE WOODSMAN and THE BRUTE are at home there. Solo,
      split screen and online.
    - New in 0.3.9d: Bonus Time online. A campaign map has three hourglasses, the same
      on both screens: the first of you to take one has it, and you both see its card,
      YOURS or YOUR PARTNER'S. With two players (split screen too) an hourglass taken
      while a card runs waits for it (NEXT under the card), and about one card in three
      is for two: Tag Team, In Step, Fair Share, High Five or Double Trouble.
    - New in 0.3.9d: fair play. A fight you leave (QUIT, SAVE AND LEAVE, closing the
      game) is no longer played fresh: CONTINUE RUN starts it again with the health and
      ammo you left it with, no Untouched bonus and nothing from its start given twice,
      and the run marks the arena REDONE. Only a real crash gives the arena back as it
      began. Changed rule files or an older save put back keep a run off the
      leaderboards.
    - New in 0.3.9d: El Gigante (Project Bingo) is a boss of arena 8 now, out on the
      Savanna, with a new fight: about a minute of shooting brings him to his knees,
      then climb him and cut; the second time, the cut kills him. A flash or any grenade
      kills the parasites on him at once, and a rocket brings him straight to his knees.
      Arena 4 is U-8's and Popokarimu's again.
    - New in 0.3.9d: no map of a run has guns or launchers lying around or in its crates
      (the Ship Deck had rocket and grenade launchers). The Savanna and the Train
      Station have their pictures in the menus. Ustanak (Nexus mod 879, by Nutelcio)
      joins the enemy mods, with his folder in mods\Enemies.
    - New in 0.3.9d: Goin' Rogue has an eleventh song, Chimerical Perfection, in the
      arenas.
    - New in 0.3.9d: RE3Controls (Nexus mod 1141) works beside the mod: in split screen
      player 2's controller picks and plays again, and its own action prompts show.
    - New in 0.3.9d: fixes from your reports. Breaking free of the anchor monster under
      half your health no longer kills you. Wesker's back gun stays on his back through
      his abilities. The hourglasses on campaign maps no longer sink into the floor.
      Some costume models (Sherry's, RE6 Chris, Claire Ultimate, Ada Damnation) no
      longer leave a black screen as an arena starts. Nobody spawns in the Burning
      Yard's shut containers. The Sewers no longer crash as they load. With the 4GB
      Patch El Gigante has the memory he needs. A dog's kill in split screen gives the
      other half its own view back at once, and a dog killed by a special, fire or
      poison stays dead.
    - New in 0.3.9e: El Gigante (Project Bingo) walks, chases you and can be climbed out
      on the Savanna: there he only stood still. While he kneels with his back open,
      shots and the flamethrower at the big parasite on it cut him too, as far as that
      round's cut goes, so a climb is no longer the only way: the last round's cut from
      the ground kills him.
    - New in 0.3.9e: when a newer version is out, a card above the Rogue menu says so,
      once per version. The game asks Rogue Launcher's server for the newest version
      once a start and sends nothing of yours. Rogue Launcher, a download of its own,
      installs, updates and switches the mod's versions.
    - New in 0.3.9e: fixes from your reports. The Sewers' trap rooms no longer keep an
      invisible floor and wall where the spiked presses were, so nobody stands on thin
      air there. In the Nightmare U-8 fight the Lickers stand still and can't hurt you
      while U-8 falls, takes a grenade or has you in its grab. No more crash just after
      SAVE AND LEAVE (an enemy was still placed as the arena closed).
    - New in 0.3.9f: a Night arena has a real night sky: Desperate Escape's dark storm
      clouds over the map, with the map's own horizon (roofs, trees, sea) dark under
      them. It is drawn from your own game's files, and the day sky comes back with the
      next arena. The night itself is lighter, so enemies are easy to make out: the
      shade is no longer black, and the fog is only a thin blue haze in the distance.
    - New in 0.3.9f: fixes from your reports. When the game's memory for loaded files
      is full as a stage loads (split screen comes closest), the mod gives it more room
      and the run goes on, where the game stopped with "inflate: ??? : -2". While you
      are dying, held or hit, your skill keys are the game's again: Battle Suit Jill's V
      works in the dying state and still fires the Stream once she stands. Three or
      four skill rings sit two by two in the corner, so they no longer cover what you
      pick up.
    - New in 0.3.9g: Nightmare Jill's clone fights as Jill's partner. She keeps
      6 to 12 m off and fires a burst every few seconds, kicks you when you come close,
      rolls aside from bullets (only a blast makes her reel) and never stands idle. The
      two cover each other: the clone fires while Jill kicks, Jill comes in as you get
      up, both raise their guns and fire at once (CROSSFIRE), and the clone runs round
      to your side or back. They never hurt each other, and in split screen each goes
      for a different player.
    - New in 0.3.9g: hourglass signs wait out the fighting. Once no enemy is within 8 m
      and nobody has been hit for 4 seconds, a small gold hourglass and its metres fade
      in over each hourglass, and an arrow at the screen's edge points to one you have
      not seen yet. MOD SETTINGS > HOURGLASS SIGNS: AFTER FIGHTS (new), ALWAYS (the old
      sign, in fights too) or OFF.
    - New in 0.3.9g: El Gigante (Project Bingo) also comes with V3, the version on its
      Nexus page now; V2 still works.
    - New in 0.3.9g: where two health changes meet, the menus say what you get: they
      multiply (Midnight Wesker's x0.7 with Predator's x0.85 is x0.595), in a perk's
      text in PERKS and the SHOP, on the SKIN row and in SKINS.
    - New in 0.3.9g: fixes from your reports. The two Majini a Shrieker calls count on
      ENEMIES LEFT, so an arena no longer ends with them still standing. A press while a
      "?" stop's result plays over the run map only closes it, no longer taking the
      first road. The boss Jill no longer stands still after her entrance. When another
      program changes the game's code as it starts, the mod waits and hooks anyway,
      where split screen could play as the plain Mercenaries match. The flame from a
      fire hit goes out when the burn ends. Jacket Leon (Leon Definitive Edition) speaks
      with Leon's voice.
    - New in 0.3.9h: finding a partner online. QUICK JOIN opens your own public lobby
      when nobody is hosting, so the next player to look finds you. A join that fails
      says why on screen: the lobby is full or gone, the host's game did not answer, you
      and the host are on different versions (and which of you updates in Rogue
      Launcher), or your partner has no Rogue Mercenaries. Players without the mod no
      longer find your public lobby in the game's own search (a Steam invite still
      reaches anyone). Online runs no longer stop at the start when the host plays an
      Ascension level with Crowded, or when a costume starts without the M92F.
    - New in 0.3.9h: Enhanced Movement and Project Bingo run together. With both in the
      mods folder, Enhanced Movement no longer turns itself off: its moves and its page
      in OPTIONS work, and El Gigante's climb prompt, doors and items still show theirs.
    - New in 0.3.9h (tester builds): BLACKOUT PROTOCOL, a new album of six songs for 150
      Credits in the SHOP's MUSIC tab: its own menu and shop songs, two for the arenas
      and two for the bosses.
    - New in 0.3.9h: fixes from your reports. The boss Jill's entrance flip no longer
      carries her through walls or stairs, and a boss is no longer moved while she
      fights you in view. The chests on the campaign maps stand on floor you can walk to
      (46 moved off ledges, roofs and thin air). The run map names Los Iluminados' arena
      by its map, with the cult a red tag on its picture. What Josh's Maximum Straight
      kills flies away at once, and the blow lands with his fist. Chris's One-Two
      Haymaker turns to its enemy and stops at it, so the last punch lands.
    - New in 0.3.9i: the mod's own fight HUD. Your health is a ring where the game's is,
      always the same length, with your gun and its rounds in it and the number beside
      it (1,200 / 1,500). What a hit took stays red, then drains; at a quarter or less
      the whole ring is red. Your partner's panel is above it, the icons of the perks at
      work beside it, the enemies left at the top. The line at the top keeps only the
      arena, Naira and keys; the pause screen's RUN card has the rest. The menus and
      shops say health in points too. MOD SETTINGS > HUD > RE5 brings the game's own
      ring and numbers back.
    - New in 0.3.9i: MOD SETTINGS is in tabs, HUD, GAME, SOUND, ONLINE, MODS and HELP
      (LB and RB, Q and E, or click one). HUD SIZE changes the fight HUD alone.
    - New in 0.3.9i: voices. The Merchant speaks in the run's shops (a greeting, a buy,
      a sale, an upgrade, a goodbye, and when you are short), and an announcer calls
      each arena, your combos of 10, 25, 50 and 100, the boss, the clear and the run's
      end. Style runs keep their own caller. The SHOP's new VOICES tab has more of both:
      The Stranger, The BSAA Quartermaster, The Arena Announcer and BSAA HQ for 150
      Credits each, and Resident Evil 4's Merchant in his own voice for 250. Y lets one
      speak. MOD SETTINGS > SOUND sets how loud each is, or OFF.
    - New in 0.3.9i: curses say what they do. The first arena a curse is fought in opens
      with a card: its name, where it came from and its text; after that a small CURSED
      tag stays. The pause screen's RUN card lists them.
    - New in 0.3.9i: Frailty and Empty Pockets only take now. Your guns use ammo and
      reload as always and kills heal nothing: every 1,000 damage your guns deal costs
      half a percent of your health under Frailty (down to a last sliver, it never kills
      you by itself), every 100 costs 10 Naira under Empty Pockets. The knife, melee,
      grenades and skills are free. An Ascension run left or lost before you clear an
      arena gives the next one the same curse.
    - New in 0.3.9i: fewer enemies with two players, online and on a split screen: an
      arena has twice a solo one's (it was two and a half times) and half again as many
      at once.
    - New in 0.3.9i: DAILY FOR TWO. ONLINE CO-OP hosts today's daily for the two of you:
      the day picks both characters, their perks, the first map and the length. One try
      a day each, apart from your solo daily, with a record of its own on the DAILY RUN
      screen. It has no leaderboard yet.
    - New in 0.3.9i: more of the solo run online. Eight more "?" stops come up (16 of
      21): Uroboros Sample, Elite Ambush, The Champion, Shade in the Ruins, The Bounty
      Board, Josh on the Radio, Hunted and Chela's Dream. Run dry on a boss and a supply
      crate drops for you; your partner sees it in blue, only you can take it. Rewards
      can be named guns after a boss or a champion, and a refine shows its card.
    - New in 0.3.9i: your partner sees the guns you really carry, not your costume's
      own, and a named gun in its weapon pack's look when they have the pack. Josh's
      Call for Backup brings Sheva online, on both screens.
    - New in 0.3.9i (tester builds): the last three bosses online. Uroboros Aheri can be
      arena 8, Uroboros Wesker is arena 12, and Wesker waits after him in a run that
      beat both alternate bosses. START AT, under TEST BUILD in ONLINE CO-OP, opens a
      run at any boss to try it; such a run banks and posts nothing.
    - New in 0.3.9j: guns go where your hand is. A run's first bag puts your guns on the
      four cells you reach first: a controller's D-pad up, left, right and down, a
      keyboard's 1, 2, 3 and 4, the gun in your hands on the first, grenades on what is
      left of them, ammo and healing around them. A gun you get later takes the next
      free one of the four (ammo and healing there stay put); what you move yourself in
      ORGANIZE stays where you put it for the run. MOD SETTINGS > GAME > GUNS GO TO:
      AUTO (what you pressed last), CONTROLLER, KEYBOARD or OFF (as RE5 files them).
      Split screen goes by each player's own device, and online too.
    - New in 0.3.9j: online fixes from the testers' logs. DAILY FOR TWO starts (it sent
      both of you back), and the Uroboros in the Furnace comes (it stayed on "preparing
      arena"). An online run starts with the same guns, bag and health as that outfit
      and supply perk solo, and your partner holds the guns they really have. The run is
      saved as each arena is won, so a connection lost on the rewards comes back to the
      same reward, paid once. A lobby with the other seat still empty says WAITING, not
      NO ROGUE MOD. A reward that doesn't fit your bag pays its shop price, not 30 times
      it for 30 rounds.
    - New in 0.3.9j: an online arena that never starts loads again by itself on both PCs
      after 20 seconds; stuck again, the host picks ANOTHER ARENA, TRY AGAIN or STOP AND
      KEEP THE RUN, and the partner sees the host is choosing.
    - New in 0.3.9j: online, Iron Grip, Chemist, Neck Snap and Regeneration no longer
      cost anything, until what they give works online too.
    - New in 0.3.9j (tester builds): the shop has no TESTS tab any more. After an online
      run, back in ONLINE CO-OP, YOUR ONLINE RUN asks once about what you played. If
      your health, guns or perks online differ from what solo would give you, an ONLINE
      CHECK card says what is off.
    - New in 0.3.9j: in the Nightmare U-8 fight the Lickers freeze while U-8 is up on
      the ceiling or down the shaft, and while you are on the floor from its hit: none
      of them hurts you, one holding you lets go, and no new one comes until U-8 is
      back. A Licker left alone no longer drops dead with a new one in its place.
    - New in 0.3.9j: The Merchant (RE4) says "Welcome!" in his full voice, not over a
      radio, and sometimes "Come back any time." as you leave. The Arena Announcer
      speaks a little slower.
    - New in 0.3.9k: online, each of you has your own Naira. What the team earns is
      split in half as it comes in, each of you spends your own half, and the shop's
      GIVE YOUR PARTNER sends 1,000 to the other one. Each of you has your own storage
      in ORGANIZE too (up to 24 kinds of item, 8 of them guns, each gun keeping its
      rounds, level and upgrades): a reward, a chest or a purchase that doesn't fit your
      bag goes there, and you sell from it.
    - New in 0.3.9k: online plays as solo does. Every perk and outfit gives each of you
      what it gives solo (a kill's rounds, refills and items go to whoever made the
      kill), every character's skills work for both of you and your partner sees them
      (Battle Suit Jill's Twin Fury with both SMGs, Krauser's arm, Claire's Biker
      Charge, Barry's, HUNK's, Piers's and Sheva's), and an online boss shows its name
      and health at the top.
    - New in 0.3.9k: the online shop and rewards show guns as solo's do, in their tier's
      colour with every trait, and sell guns again (the Grenade Launcher too); a refine
      shows RARE -> EPIC and its bonuses, NEW STOCK its free restocks. The stage clear,
      the run map and the run's end are solo's screens on both PCs: BEST CHAIN, HITS
      TAKEN and contracts, the whole map at the route vote, your own Credits, NEW BEST
      RUN and achievements. The big Majini take as many hits as solo, and an ARMORED
      elite's armor wears down.
    - New in 0.3.9k: online runs go on the leaderboards. Each PC posts its own run and
      the CO-OP board shows the two of you as one row, the host first. BOUNTY pays an
      online run +10% and it counts towards the weekly online goal; feats and CAREER's
      headshot, melee and explosive kills count online too, and an online run you saved
      and then gave up is posted as well. Every board now goes by points, each player
      once with their best run.
    - New in 0.3.9k: online fixes. The game no longer drops you at "Preparing your
      reward choices"; a guest in a different outfit no longer stops arena 1; when U-8's
      grab or Uroboros Wesker's tornado kills one of you, the other fights on; Uroboros
      Aheri stays, the Uroboros comes at once, Jill shows no grab prompt and her
      supplies are in the hall; HUNK's rocket launcher is back each arena; a "?" stop
      with no fight no longer loses the rest of the run's Credits; two players whose FAN
      MAPS switch differs can still join each other. Tester builds: START AT gives both
      of you fully upgraded guns and a rocket launcher.
    - New in 0.3.9k: opening the map on the Marshlands (Stilt Village, Palisade Village)
      no longer crashes the game.
    - New in 0.3.9k: voices. Resident Evil 4's Merchant is the Merchant everyone begins
      with, and SHOP > VOICES has two new ones for 150 Credits each: The Duke, from
      Resident Evil Village, and The Merchant (RE4R), from the Resident Evil 4 remake.
      The Back-Room Courier, The Stranger and The Arena Announcer are out for now. Goin'
      Rogue has a twelfth song, The Run MUST DIE, in the arenas.
    - New in 0.3.9l: online, the rest of the run plays as solo's. Empty Pockets takes
      each player's own Naira; the wounded soldier's gift is each player's at the boss
      arena; Ascension's Swift enemies are as fast on both PCs. CONTINUE ONLINE RUN
      after a connection lost mid-fight plays that arena again with the health and ammo
      you each had then (no Untouched bonus). The Field Medkit's full heal waits until
      you are hurt, and the Striker and the Chicago Typewriter keep their bigger
      magazine and endless rounds online.
    - New in 0.3.9l: four more "?" stops come up online: The Executioner's Promise (his
      men guard him on both PCs, then one hit), The Quartermaster's Bet (no ammo drops,
      the rounds left pay at the clear), Wesker's Test (knife and flash grenades) and
      The Signal Flare (hold the ring together, then each of you picks from the crate).
    - New in 0.3.9l: online bosses as solo's (tester builds have them on). From arena 2
      some forks of the run map offer a champion fight: the champion's title on both
      screens, its affixes from arena 6, its pauses where it can't be hurt and its rage
      under a third of its health. Uroboros Mkono joins Wesker's adds in the finale,
      Uroboros Aheri's slimes, tentacles and cores give rounds to the nearer player, and
      an add left stuck after its boss falls is taken away. Village, Ancient Ruins and
      the Experimental Facility join the online routes, and HOST ARENA lists every map
      of them.
    - New in 0.3.9l: MUSIC has a third game tile, MERCENARIES REUNION (with the Gold
      Edition's files): the Reunion theme in the arenas and boss fights, Colors -Reunion
      Mix- in the menus and Dreamy Loops -Reunion Mix- in the shops, looping without a
      break. It is on after the update beside what you had on, and stays off once you
      switch it off. The three game tiles show pictures made from your own game's art.
    - New in 0.3.9l: fixes from #bug-reports. Online, a kill at full health no longer
      saves up its heal for your next hit (hits that seemed to do nothing), and The
      Sewers no longer drop both players under the floor. The SHOP's little faces show a
      modded character's own picture. A rocket launcher fired empty as an arena ends
      comes back at the clear, and a Striker kept in storage comes back a Striker. A hit
      while an enemy holds you takes at most a quarter of your health. T taunts on the
      keyboard, and the taunt cards show the button.
    - New in 0.3.9l: more fixes from #bug-reports. With the 4GB Patch the mod's item
      pictures stay after the first arena (the Grapple Gun's); the Ship Decks no longer
      put Majini on decks they can't leave; no crash at an arena's end when the music
      changes (Nightmare Popokarimu's); split screen no longer flashes the game's old
      health rings behind the mod's.
    - New in 0.3.9l: online, the enemies still standing when an arena is won fall
      instead of fighting on under the screens, a new gun's rounds fit its magazine, and
      the results screen says what it waits for. The Duke and The Merchant (RE4R) have a
      new set of lines.
    - New in 0.3.9m: MOD SETTINGS > SOUND sets MASTER, MUSIC VOLUME, EFFECTS, CHARACTER
      VOICES, AMBIENCE, MENU SOUNDS, STYLE VOICE and CUES, each OFF or 1 to 10 on top of
      RE5's own OPTIONS, with a sample at each step. The music dips while the Merchant
      or the announcer speaks, and the mod's sounds go quiet while the game is behind
      another window. CUES are short sounds: your skill is ready again, the arena's last
      enemy, an hourglass's sign, a curse's card. The RUN card (F7 in an arena) has the
      same SOUND rows.
    - New in 0.3.9m: MOD SETTINGS has a KEYS tab: the mod's keys and combos. A, then the
      new key or mouse button (the wheel click and side buttons too); X picks a
      controller combo (LB with one more button). A key another of the mod's rows had
      swaps over; a key RE5 also uses (your own RE5 keys) shows a ! naming its action
      and asks KEEP IT or PICK ANOTHER. RESET KEYS and RESET SOUND put everything back.
    - New in 0.3.9m: RANDOM, the first tile on CHARACTERS (Men10doh_Mike's idea): who
      you play is drawn as the run starts, with a short reveal (A skips it). Any outfit
      you have open with its build, the character's own three perks, never the same
      character twice in a row; X on a character's tile leaves them out of the draw. In
      split screen both players can pick it; online the lobby draws at once. The run's
      end shows a RANDOM PICK chip, and two achievements go with it: ROLL THE DICE and
      WHEEL OF FORTUNE.
    - New in 0.3.9m: picked LEAVE SHOP too soon? B on the run map (Esc, right click)
      takes you back to the shop as you left it, with what you bought and the same
      prices, until you choose a route (in split screen and online, until you vote). Not
      after a "?" stop.
    - New in 0.3.9m: fixes from #bug-reports, online. Enemies drop ammo only for guns
      one of you two carries, and an item your partner picked up with a full bag no
      longer stays on your ground. Holding a herb or a first aid spray no longer sends
      the next one to storage: it takes a free cell.
    - New in 0.3.9n: NIGHTMARES online (with the online bosses of test builds). Each
      boss arena offers two bosses as in solo runs, and once you have won it one of them
      is its NIGHTMARE, on both PCs: Jill with her violet clone, two Popokarimu, U-8
      with Lickers, Aheri with armed Majini (each one's death drops ammo for the player
      nearest it), and the mutators (Swift, Burning, Vampiric, Escort, Last Stand,
      Hunter). Beaten, it pays each of you an Epic or better reward, Naira x1.5, a key
      and a run perk, and opens the next length and its achievement on each PC. Arena 4
      can be U-8 or Popokarimu from your first run.
    - New in 0.3.9n: the new enemies come online, the same on both PCs: from arena 2 the
      Shield, Bomber, Brute, Runner and Leech Majini, heads bursting into plagas, big
      ones breaking in mid-arena (an Executioner, a Giant, a Chainsaw Majini...),
      enemies from other maps, and the host's mods\Enemies enemies (a PC without that
      mod shows the base enemy and says so). Hunted's hunter is one of the big ones.
    - New in 0.3.9n: the CUES are the game's own sounds: rising notes when your skill is
      ready, a drum hit at the arena's last enemy, a glass chink at an hourglass's sign,
      an Uroboros roar at a curse's card. The SOUND tab's samples too: EFFECTS an M92F
      shot, AMBIENCE the Public Assembly's background.
    - New in 0.3.9n: DAILY RUN is calmer: three rows, each with its card. PLAY TODAY'S
      RUN shows who, the length, the day's perks and your tries; once played, your
      score, how far you got, your place on today's board and tomorrow's run. FOR TWO
      shows today's daily for two and your try, YOUR DAYS the five days before today and
      your best. NEW BEST marks a daily that beat your best, and Y opens today's board.
    - New in 0.3.9n: Krauser's mutated arm no longer draws an explosion and a white
      flash on every enemy it hits. Its hits, throws, arrows and the shake as it lands
      are as before.
    - New in 0.3.9o: Josh's Call for Backup while Sheva is already out (two Joshes
      online, or a stop's radio partner) brings Jill to fight beside whoever called, on
      both PCs, instead of covering fire nobody could see. The Backup ring reads SHEVA,
      then SHEVA + JILL. A call nobody can answer keeps its charge and says why (BACKUP
      CAN'T COME ... CHARGE KEPT).
    - New in 0.3.9o: online hourglasses each count on their own. An hourglass one of you
      takes goes from both screens, and the next one either of you takes starts its own
      card instead of YOUR PARTNER TOOK THAT ONE FIRST (that shows only when you both
      reach the same one).
    - New in 0.3.9o: an online run no longer drops your partner when Steam briefly says
      they left (Steam losing its servers for a moment, seen on a Steam Deck) while
      their game is still playing with yours: Steam's word counts only after 15 s with
      no word from their game.
    - New in 0.3.9p: NIGHTMARE EL GIGANTE (with Project Bingo). Once you have beaten El
      Gigante as he is, arena 8 can offer his Nightmare: after your first cut (on a
      climb, or at his open back) the ground shakes again and a second El Gigante walks
      in, ash grey, with 60% of the health and one mark at half (one climb and cut ends
      him). Both have to fall, and while you climb one the other stands still. It has
      its own achievement, and Sweet Dreams now counts eight Nightmare bosses.
    - New in 0.3.9p: online, a player who is down until the next arena watches from
      behind their partner (the right stick or the mouse turns the camera round them),
      or flies a drone over the arena with Y (F). A (E, a left click) pings the enemy in
      the middle: your partner sees a red mark on it with its distance for 5 s. The
      strip at the bottom shows who you watch and the enemies left. MOD SETTINGS > KEYS
      has five new rows for it.
    - New in 0.3.9p: Enhanced Movement is limited in Rogue runs, solo and online: its
      dodge, gun changes (fire rate, damage, range, reload), speed changes and drone are
      off from the first arena to the end screen; moving while shooting stays. The
      story, the game's own Mercenaries and its page keep all of it, and your EM
      settings are back after the run. MOD SETTINGS > MODS says ENHANCED MOVEMENT
      LIMITED IN RUNS.
    - New in 0.3.9p: Josh's Backup call while Sheva is already out (two Joshes online,
      or a stop's radio partner) really brings Jill now (0.3.9o asked the game for an
      outfit of hers no run loads, so only Sheva came). A call nobody can answer says
      why on both screens.
    - New in 0.3.9p: a mouse click on SELL in ORGANIZE sells again (since SELL became a
      short hold, a click did nothing). The pad's A, Enter and Space keep the hold, and
      ABANDON RUN still needs it.
    - New in 0.3.9p: online, when the partner is lost on the way to the next arena, the
      run's stop says who left and the game goes back to ONLINE CO-OP so the rejoin can
      start (it sat on an error box).
    - New in 0.4.0: the public release of everything the tester builds brought since
      0.3.9b (the New in 0.3.9c to 0.3.9p lines above): online co-op plays the whole run
      as solo does, with your own Naira, the shop's refines, perks, skills, "?" stops,
      hourglasses, Daily for Two and the leaderboards with BOUNTY; NIGHTMARES; new
      arenas with night and fog; the fight HUD, MOD SETTINGS' tabs, SOUND and KEYS;
      voices; RANDOM; and many fixes. The online bosses stay in test builds (see ONLINE
      CO-OP).
    - New in 0.4.0: UNRANKED runs, to play with your mods as you set them (a player's
      idea). RUN LENGTH has a RANKING row under ASCENSION, and DAILY RUN and STYLE RUN
      have it under PLAY: RANKED, as before, or UNRANKED. An UNRANKED run leaves
      Enhanced Movement, QOL Fixes and your other mods as you set them and is never sent
      to the leaderboards (no BOUNTY); it pays Credits, unlocks, STATISTICS and this
      PC's achievements as any run. An UNRANKED tag sits under the enemy counter all run
      and the end screen says UNRANKED. Online the host picks it, and BROWSE HOSTS and
      the lobby show it before anyone joins.
    - New in 0.4.0: Enhanced Movement has boards of its own. On the leaderboards LT (Z
      on the keyboard) shows ALL, WITHOUT EM or WITH EM, and each side counts its own
      places; ALL marks the runs played with Enhanced Movement EM. Your run's end and
      DAILY RUN show your place on your run's side.
    - New in 0.4.0: QOL Fixes in ranked runs. Six of its game switches are held off in a
      ranked run and come back after it: SkipDyingState, ProDyingBarOverride,
      DisableInventoryReloads, ExtraAICommands, RE4MercsScoring and FourPlayerMercs. Its
      fixes, look and controls stay. MOD SETTINGS > MODS has a QOL FIXES line while it
      is in the game; UNRANKED runs keep all of it.
    - New in 0.4.0a: ONLINE CO-OP is a page of doors: QUICK JOIN, BROWSE HOSTS and HOST
      big, DAILY FOR TWO and A FRIEND'S INVITE small, and your saved online run's banner
      on top. The run's settings moved into the lobby: under its title the host sets
      ARENA, LENGTH, ASCENSION and RANKING as tiles; the guest's say THE HOST'S, and a
      change after the guest's READY takes that READY back and flashes CHANGED on the
      tile. HOST opens a public lobby; View (M) makes it FRIENDS ONLY while nobody has
      joined, and RB invites a friend either way. Once both are READY, STARTING IN 5
      counts down. The host can REMOVE a partner (RB twice), each card shows the
      player's record, QUICK JOIN skips lobbies above your highest Ascension, and AGAIN
      TOGETHER (Y at an online run's end) takes you both back into a new lobby together.
    - New in 0.4.0a: a friend's Steam invite is heard on any screen. A box shows who it
      is, their arena and run: A JOIN, or B NOT NOW, and the invite then waits 5 minutes
      on ONLINE CO-OP's A FRIEND'S INVITE door. In a solo arena the RUN card has JOIN
      (it saves and leaves first); in an online run or lobby only a note shows. Steam's
      JOIN GAME on a friend's name joins after 5 s, and starts RE5 first if it is
      closed.
    - New in 0.4.0a: night skies the right way round. On the Civilian Checkpoint the
      night clouds were squeezed and stood on end (that map repeats its sky ten times
      round); they now lie flat at the right size. The Checkpoint's night is also
      clearly darker, and the Village's a little.
    - New in 0.4.0a: a saved online run survives a crash or a closed game: the next
      start keeps it for CONTINUE ONLINE RUN instead of settling it. The crash itself, a
      music change while the old arena still stood, is fixed too.
    - New in 0.4.0a: online, the drone of a player who is down flies over the whole
      arena (it took the last solo run's map and stopped in the middle of open ground),
      stops only at walls you can see, and turns at a sane speed with the mouse.
    - New in 0.4.0a: The Gorge: its breakable boulders and two of its doors are gone, so
      enemies no longer get shut in behind them.
    - New in 0.4.0b: a boss arena's supply crate is worth the walk. It comes once you
      are running low (under about a quarter of a crate left, not only bone dry), drops
      on the side away from the boss, and holds a handgun stack's worth for the gun
      drawn: 50 handgun, 100 SMG or machine gun, 20 shells, 17 rifle, 5 magnum or 3
      grenade rounds. Sheva's Scavenger crates hold half as much again. Normal arenas
      with Supply Line keep the small crates. Thanks to MrPatriot for the idea.
    - New in 0.4.0b: with Project Bingo, Los Iluminados can turn up on any map. From
      arena 3 a Zealot joins the Majini now and then (about 1 in 8), and the run map
      offers their own arena about once every three arenas, never two in a row ("You
      hear chanting. Far from home."). A new feat, Missionaries: clear their arena on 5
      different maps. Thanks to MrPatriot for the idea.
    - New in 0.4.0b: Project Bingo online. When both PCs run the same Project Bingo,
      online runs get its Zealots, the Bella Sisters and, with V3 on both, El Gigante at
      a boss arena: either of you can climb him, one at a time. The lobby shows PROJECT
      BINGO V3 and V3 READY under each player, BROWSE HOSTS a BINGO V3 chip. A new feat,
      Giant Slayers: beat El Gigante online with both of you having climbed him.
    - New in 0.4.0b: Nemesis is a boss. With his mod in
      RogueMercenaries\mods\Enemies\Nemesis, a SHORT run's arena 4 can offer him once
      you have beaten Uroboros, on Public Assembly at night. Three acts: his gatling
      behind armour (gun hits do 60%, explosions full), ROCKETS (a red laser settles on
      you for 2 s, then the blast lands there: get behind cover) and THE HUNT (lose him
      and he comes back behind you). Between acts he drops to a knee with a supply case
      at his feet, and a Rocket Launcher hit sends him to his next knee. Achievements
      S.T.A.R.S. and Nightmare Nemesis. Online, a partner without his mod sees a Gatling
      Majini in his place.
    - New in 0.4.0b: the run's shop has no tabs: UPGRADES, GUNS and SUPPLIES are rows on
      one screen (LB and RB jump between them) over a bar with X RESTOCK, Y ORGANIZE and
      LEAVE SHOP. Across the top are the guns you carry with their level and rounds, and
      the gun an offer is for lights up with what it changes (LV 2 > 3, +12 RDS). Ammo
      for a gun you are low on says LOW, a square you can't afford SHORT, a bought one
      BOUGHT. B leaves the shop, but not when tapped twice on the way out of ORGANIZE or
      MUSIC. NEW STOCK is RESTOCK now.
    - New in 0.4.0b: a finished look for the ROGUE HUD: lit plates with a gold line and
      soft shadows. Your health ring has a notch every tenth and says FINE, CAUTION or
      DANGER with a heartbeat; it blinks on a hit and its number rolls. Your partner's
      panel shows their face. The HUD slides in as a fight starts, and each kill knocks
      the enemy counter (gold at 3 or fewer). The menus keep their look.
    - New in 0.4.0b: online, the lobby is one grid: left and right move along the tiles
      or the bar, up and down between them, and A on a tile opens its choices as a list
      (A sets, B keeps the old one). B asks LEAVE? before you leave. The line under the
      tiles says what the cursor is on and its buttons.
    - New in 0.4.0b: once both are READY, STARTING IN fills the screen on both PCs: a
      big 5 to 1 with a tick each second, both names and a bar, then GO. A READY taken
      back shows COUNT STOPPED and who.
    - New in 0.4.0b: the host's empty seat has LB POST ON DISCORD: a card of your lobby
      with a JOIN link goes to #online-search on the mod's Discord (again after 2
      minutes), and the link is copied for you to paste. The link joins from a browser
      too, starting RE5 if it is closed, also when you are not Steam friends. After an
      online arena together, RB INVITE <NAME> invites that partner straight away.
    - New in 0.4.0b: online runs have their own leaderboard, ONLINE, and today's daily
      for two DAILY FOR TWO; split screen has SPLIT SCREEN (CO-OP is gone). RT (C) picks
      a length on those. ONLINE CO-OP has a LEADERBOARDS door, and the boards are on a
      web page: https://152.70.9.24/boards
    - New in 0.4.0b: online, the drone of a player who is down flies three ways: LEVEL
      as before, ANGLE and ACRO (a racing drone's throttle, flips with B). MOD SETTINGS
      > KEYS sets DRONE FLIGHT and DRONE PAD, and the D-pad changes the mode in the air.
      Fast into a wall it crashes; fast into an enemy, the enemy flinches. In ANGLE and
      ACRO a crash near enemies blows up, once every 30 s. X sounds a horn. Your partner
      sees the drone and hears it (MOD SETTINGS > SOUND > DRONE).
    - New in 0.4.0b: Rogue Launcher 1.2: MODS has COSTUMES, ENEMIES and MOVEMENT beside
      WEAPON PACKS. GET opens the maker's page at the right file, and once your browser
      has downloaded it the launcher unpacks it into the right folder. Nothing comes
      from our server.
    - New in 0.4.0b: fixed: Jill's clone fires her bursts; a champion fight's champion
      comes within about 20 s; skill moves animate again where the mod checked the game
      too early at start-up (Jill Battle Suit's, Chris's and the others'); split
      screen's UNRANKED tag sits on the line between the halves; after a dog's kill in
      split screen the other half gets its camera back; the downed player's camera keeps
      a level horizon; online, a beaten Uroboros or U-8 dies however the last damage
      lands, the megaphone Majini keeps his head, a skin picked in the lobby is worn
      from the first arena, and the next arena loads with one of you down. Executioners
      and dogs leave a fallen co-op player for the one standing.
    - New in 0.4.0c: something new for your Credits. SHOP > LOOKS sells the Field Crate
      (5,000 Credits, its odds on the square, Y shows what's inside): a reel spins and
      lands on a gun finish or a name look (plate, colour, badge or title) in one of
      five rarities. Every finish you get is your own, with a pattern number and a wear;
      they wait in the WARDROBE's FINISHES, one worn per gun, and X twice scraps a spare
      for 1,250. X opens five at once. A Marathon win, a new CAREER tier and your first
      daily of the week give a free crate. LOOKS also sells six poses (7,500 or 10,000:
      Wesker's Taunt, Jill's Whistle, the boss Wesker's Hurricane Kick...) that your
      character plays at the stage clear in place of the taunt. Online your partner sees
      your finish and your pose.
    - New in 0.4.0c: a skill's levels do more than charge it faster. Every move has its
      own Lv 2 and Lv 3, each with a trick on top of the old boost (Lv 2 still charges
      25% faster, Lv 3 still hits 50% harder): Chris's Haymaker holds two, then ends in
      a shockwave; Sheva marks 8 for 14 s; Rebecca's Field Surgery leaves you both
      untouchable, then a green mist; HUNK's strike leaves napalm; Josh's Sheva brings
      your best gun, then comes every arena. A character with several moves levels each
      on its own: two moves 4,000 and 7,000 each, Battle Suit Jill's four 3,000 and
      5,500 each, two of them a shop (RESTOCK draws again). The RUN card's YOUR MOVES
      row and the SKINS screen show each move's levels. Online each of you buys your
      own.
    - New in 0.4.0c: Sherry's G-Virus Surge, reworked (she could hardly go down). 10
      kills fill it (a kick counts two), no longer losing health. For 10 s she glows
      red, each kill heals her 10% (a green +10% by the ring) and no hit makes her
      flinch: no untouchable, no full heal. Lv 2: each kill adds a second, up to 16; Lv
      3: 15% a kill and her kicks floor all but bosses. Regeneration stops at 60%, and
      G-Virus gets her up at 25% with her surge ready. Two get-up perks (G-Virus, Second
      Wind...) no longer add up, for anyone: one get-up an arena, the better one.
    - New in 0.4.0c: from 28 December the daily run also draws the modded characters and
      the mods' outfits, each character as likely. TODAY names the mod and its makers.
      Without the day's mod, GET <NAME>'S MOD is on top (your try waits) and PLAY ANYWAY
      plays the day's character in that costume's own model, on the same board. Once
      today's is played, TOMORROW says if its mod is missing and gets it; COSTUME MODS
      counts the missing ones and points to Rogue Launcher's GET ALL MISSING. DAILY FOR
      TWO never puts both of you in one costume slot.
    - New in 0.4.0c: Goin' Rogue has a thirteenth song for the arenas, Out With The
      BANG!
    - New in 0.4.0c: fixed: Project Bingo's El Gigante no longer crashes the game as the
      Savanna closes after NIGHTMARE EL GIGANTE; with Plague, Toxic, Shock or Cryo on
      the flamethrower, its flame and its poison kills count for 'kills with an
      elemental gun' (and as flamethrower kills).
    - New in 0.4.0d: fixed: the weapon packs' guns show their own pictures, also when
      the pack came from Rogue Launcher: the Chicago Typewriter shows its Thompson, not
      the AK-74, and the Red9, Striker, Killer7, Blacktail, Matilda, High Roller, Drake,
      Pale Rider and Muramasa their own.
    - New in 0.4.0d: fixed: Uroboros Aheri's main core comes out. Once she has waited
      20 s with it in, her front cores break (they only flinched) and out it comes, on
      Nightmare too.
    - New in 0.4.0d: fixed: Arena 13 (the Hangar) no longer starts on a black screen.
    - New in 0.4.0e: Nightmare U-8 gives you room to breathe. Its Lickers come two at a
      time on a 40 s clock: none at the start, the first pair 40 s in, the next 40 s
      after the last of a pair fell, and none while U-8 is away. "Something crawls in
      the vents." warns you 5 s before, and they drop in on the far side of the
      platform. Each one killed drops ammo for the nearest player, a pounce can't finish
      you (the Licker flinches off), and those still out drop dead with U-8. Online the
      same on both PCs.
    - New in 0.4.0e: the flamethrower burns online as in solo runs, for both of you: its
      level, rarity, refine and perks count, and its element's burn, poison, freeze or
      arcs land on what is in the flame. Online only the game's own flame hit before.
    - New in 0.4.0e: fixed: a tester build's logs, sent after an online session or a
      crash, reach us again (from 0.4.0b they were turned away).
    - New in 0.4.0f: WARDROBE has its own spot under PERKS. Try on a name card, pick gun
      finishes, set your taunts, choose voices and music, and save three outfits. Pick
      an owned look in SHOP to go straight to it.
    - New in 0.4.0f: Wear four taunts. Tap both sticks or T for the top one, or hold and
      choose with the D-pad or 1 to 4. The Taunt Crate has 20 to collect at 7,500
      Credits per draw, with no repeats.
    - New in 0.4.0f: Midnight Wesker dodges a hit every six seconds and kicks back on
      the third dodge. His dash now covers 7 m, his lunge ends in a knee and his burst
      uses the Hurricane Kick. Hits no longer interrupt his Uroboros attacks.
    - New in 0.4.0f: Online chests reward whoever breaks them, even when the guest
      shoots first. A refine goes to the gun you held at the time. Your Fidelity Card
      counts your own chests, even after you continue a run.
    - New in 0.4.0f: Nemesis brings his Gatling gun to the first phase of the fight
      again. You still need the Nemesis mod for his appearance.
    - New in 0.4.0f: Claire's Biker Charge stops at railings and ledges. Other moves
      that carry you forward check the path along the way too.
    - New in 0.4.0f: Online, earn achievements for your own play and see new enemy cards
      the first time you meet them. Bosses are on by default. DAILY FOR TWO can start in
      a campaign area.
    - New in 0.4.0f: Online weapons show their element on both screens, including
      flamethrower streams. Look for the cloud from Plague, the blast from Explosive and
      a single boom when the drone hits.
    - New in 0.4.0f: Taunt within 4 m of an enemy to keep a chain going and gain a
      second in a Style stage. It works once every 12 seconds. Your online partner can
      see the taunt you chose.
    - New in 0.4.0f: The Tricell Lab Bench offers three elements and a random choice
      online. A chest can give a gun, and your third chest with the Fidelity Card
      guarantees one.
    - New in 0.4.0f: Each player repays Irving's Loan from their own wallet. Slip away
      from the Executioner or take Marked and you can both see who comes after you.
      Josh's supply drop arrives as the next arena begins.
    - New in 0.4.0f: Lazy Killer gives its owner six seconds between kills online. The
      Merchant pays its owner three quarters of the value of a gun sold, while the other
      player still gets half.
    - New in 0.4.0f: Weapon packs now follow the player who has them. See your partner
      holding the grenade launcher or Thunderclap. A spent rocket launcher returns at
      the clear.
    - New in 0.4.0f: Online, a missing costume mod falls back to the original outfit.
      Kijuju Majini wear matching clothes on both screens. At Backup level 2, Josh gives
      Sheva his best gun.
    - New in 0.4.0f: At higher Ascensions, look for more kinds of elite enemies online.
      Lose the first arena with a Cursed start and your curse follows you into the next
      eligible run.
    - New in 0.4.0g: Try ONLINE CO-OP with two to four players. Leave TEST BUILD on,
      choose HOST and use RB to invite friends. Wait for everyone to join before
      pressing READY. Everyone needs 0.4.0g.
    - New in 0.4.0g: In a group of three or four, share Naira as you earn it, pick your
      own rewards and vote on the next route. The team box has 24 spaces. Start a fresh
      run for this trial.
    - New in 0.4.0g: Chris plants his feet before the Hook. Listen for the thump when it
      connects. Teammates see a lighter puff of dust.
    - New in 0.4.0g: Your stage-clear pose starts as the tally opens, including on split
      screen.
    - New in 0.4.0h: The four-player lobby shows all four cards from the first invite.
      Find your gold border, check outfits, ping and READY, and press X for perks.
    - New in 0.4.0h: Fixed a connection problem that could leave three or four players
      waiting after the arena loaded. Everyone in the group needs the same build.
    - New in 0.4.0h: Open seats close when the countdown starts. Take back READY to
      reopen them. If the second player leaves, the lobby tells you to fill P2.
    - New in 0.4.0h: Against El Gigante online, each player sees when they can climb.
      Only the rider sees the Cut prompt.
    - New in 0.4.0h: Field and Taunt Crates have distinct artwork in the menus and
      when you open them. The drops and odds stay the same.
    - New in 0.4.0i: Playing with three or four? Everyone needs 0.4.0i. CONTINUE shows
      your saved group size and seat. Rejoin in the original order.
    - New in 0.4.0i: BROWSE HOSTS shows how many seats are taken. Hold RB or Shift when
      choosing QUICK JOIN to look for the last seat in a group of four.
    - New in 0.4.0i: Lobby cards show perks and explain who is missing. If P4 leaves
      before the countdown, the other three can still start.
    - New in 0.4.0i: When several players face the same number of enemies, new arrivals
      take turns targeting them. P3 and P4 should see more of the action.
    - New in 0.4.0i: After an online run or interrupted trip, you can answer the survey
      over the co-op menu without a false return warning.
    - New in 0.4.0i: In a trio or squad, Josh can call in one Sheva and one Jill between
      all players. Neither takes a player's spot.
    - New in 0.4.0i: Your teammates keep their places on the HUD when they go down or
      use Drone View.
    - New in 0.4.0i: Look for your own Supply Line crate in gold. Blue markers show
      which teammate owns each nearby crate.
    - New in 0.4.0i: Everyone sees who opened a chest. Only the player who opened it
      gets the loot card.
    - New in 0.4.0i: Gun damage now accounts for the health limit on big bosses in
      groups of three or four.
    - New in 0.4.0i: If one of the last two enemies goes eight seconds without a hit, a
      marker helps you find it.
    - New in 0.4.0i: Try Relay and Shared Takedowns at group hourglasses. Against a
      boss, take turns landing hits with a teammate for Duo Burst.
    - New in 0.4.0i: Check who picked up the hourglass, which challenge comes next and
      how the team split the reward.
    - New in 0.4.0i: The shop shows who will receive your Naira and how much each of you
      will have left. Check who is still shopping before you travel.
    - New in 0.4.0i: See each player's route vote and which paths are tied. A bounty
      shows your share of the cost before you vote.
    - New in 0.4.0i: Open RUN to check teammates' health and ping. You can see who asked
      to leave and who voted against it.
    - New in 0.4.0i: If an arena is slow to start, the host can see who is still
      loading. Guests can follow the host's decision after a failed retry.
    - New in 0.4.0i: Trios and squads can choose AGAIN TOGETHER after a run. Everyone
      has to agree.
    - New in 0.4.0i: Before your first READY, check the name and privacy setting your
                     friends will see. Use Tab or the right stick to inspect a player.
    - New in 0.4.0i: In group fights, hold Tab or the right stick and press Up to mark a
                     target or Down to ask for help. Help takes priority over taunts.
    - New in 0.4.0i: Open your inventory and hold Tab or the right stick. Choose a
                     teammate with Left or Right, choose ammo with Up and offer one
                     round with Down. Close the inventory to finish.
    - New in 0.4.0i: Teammates show their skill status by their health. In RUN, switch
                     between players and compare their gear, curses and moves.
    - New in 0.4.0i: After a group battle, check kills, assists and Naira for each seat.
                     Look back through earlier arenas and see who received a reward.
    - New in 0.4.0i: Your saved group shows the last safe checkpoint. The host can
                     recover accepted votes when the same players return to the same
                     fork.
    - New in 0.4.0i: A short low tone tells you when your skill is ready. Preview it by
      moving CUES in MOD SETTINGS > SOUND.
    - New in 0.4.0i: The Rogue HUD moves aside so you can see a pickup's picture, name
      and button on either side of the screen.
    - New in 0.4.0i: Arena results wait for your stage-clear taunt or pose, including
      both players on split screen. Nearby enemies or a five-second limit can still end
      the wait early.
    - New in 0.4.0j: Added a safeguard for a host crash during online play. A broken
      connection can still end the session.
    - New in 0.4.0j: Changing a gun finish while an arena loads should no longer cause a
      missing file crash.
    - New in 0.4.0j: Josh's backup can move away from him and fight on its own. In a
      trio, Sheva uses the last available player slot.
    - New in 0.4.0j: The host controls Jill in trios and both helpers in groups of four.
      Their shots should now match the damage enemies take.
    - New in 0.4.0j: Backup damage and kills count toward the teammate who called for
      help. A third call keeps its charge while both helpers are out.
    - New in 0.4.0k: In MOD SETTINGS > GAME, set FIELD OF VIEW for walking and pickups
      and AIM VIEW for shoulder aim. Choose ORIGINAL or 40 to 60 degrees in steps of
      two. Scopes keep their own zoom.
    - New in 0.4.0k: Try COLOUR TINT in a green street. SOFT tones down the cast and
      NEUTRAL goes further. ORIGINAL brings it back.
    - New in 0.4.0k: Turn on MOVE WHILE AIMING to walk while aiming, shooting and
      reloading in Rogue and regular RE5 outside Versus. Use the movement keys or the
      stick opposite aim.
    - New in 0.4.0k: Starting or continuing a ranked run with MOVE WHILE AIMING on puts
      it in WITH EM, even if you switch it off later. Either player can put a pair in
      WITH EM.
    - New in 0.4.0k: After you rejoin an online run, the first gift of Naira should show
      up once, even if you are still picking your reward when it arrives.
    - New in 0.4.0k: The Merchant (RE4R) has seven replies when you sell items and eight
      when you are short of Naira.
    - New in 0.4.0k: The red marks under PHASES LEFT now count down for bosses and
      champions, including Nemesis. One red mark means you are in the last phase.
    - New in 0.4.0k: Super Salvador and other large enemies should no longer start or
      get moved behind the fences in Public Assembly.
    - New in 0.4.0l: If you finish an online arena down, ON REVIVE shows how much health
      you will return with. Buying a heal updates it right away. At full health, even
      after RESTOCK, you cannot buy another heal.
    - New in 0.4.0l: Hourglass signs and sounds now wait until you can pick up the
      hourglass. When you open a container, the sign points to the pickup.
    - New in 0.4.0l: Excella can now reply to her partner without the game closing when
      she wears Experimenter. Install the full Excella the Experimenter download,
      including the voices.
    - New in 0.3.6b: Ammo Belt really makes every ammo stack half again as high: handgun
      75, machine gun 225, shotgun and rifle 45, magnum and grenade rounds 18. It aimed
      below the game's own stacks and changed nothing; the other perks and skins that
      make a stack bigger had the same fault and now count from the game's stack too
      (Sharpshooter's rifle rounds 60, Weapon Expert's handgun rounds 100, Heavy Metal
      Chris's handgun rounds 150).
    - New in 0.3.6a: Ammo Belt and the other perks and skins that make stacks bigger
      (Sharpshooter, Weapon Expert, Point Man, Magnum Specialist...) work in every arena
      of a run: from the second arena on, the stacks you carried kept the game's size.
    - New in 0.3.6: Endless: past the 13th arena each boss arena draws its bosses at
      random among every one you have opened: three to choose from, then two, then one.
      A boss's health past the game's limit (32767) now counts: your damage to it is cut
      by how far past it was, so later bosses keep getting tougher.
    - New in 0.3.6: Reapers come out to fight. They stayed hidden until something hit
      them, and had 10000 health; now 1500, as in the game's Mercenaries.
    - New in 0.3.6: Heavy Metal Chris's text: the Gatling in every shop costs 10,000
      Naira (it said 100).
    - New in 0.3.5b: Bonus Time, the Mercenaries maps' own pickup that only gave the
      game's hidden points, now does something in a run. In a normal run it starts a
      BONUS TIME card, a mission with its own time (both players' kills count). Finish
      it: a tenth of the arena's par on its score, twice a chest's Naira and a better
      next reward for the one who picked it up. Miss it: the next arena has a few more
      enemies. A new one replaces a card under way.
    - New in 0.3.5b: Bonus Time in a style run: +30 seconds on the stage's clock.
      Missions done add 5 to 20 seconds by how hard they are, a missed one takes 5. A
      stage gains at most 45 seconds; the seconds over that are worth points. A stage
      that lasts past 2:25 gets a fourth, harder mission worth double.
    - New in 0.3.5b: Hunted (the "?" stop): after your choice it says what is coming
      ("The Executioner is coming.", "You hear a chainsaw in the distance."...), and
      that one breaks in. Before a boss arena it comes in with the boss, as an elite.
    - New in 0.3.5b: Enhanced Movement no longer turns itself off now and then at the
      game's start (one of its checks found the mod's camera hook first). If it ever
      does, MOD SETTINGS says TURNED ITSELF OFF instead of RUNNING.
    - New in 0.3.5b: The daily run's first arena loads its character's special: Battle
      Suit Jill's Twin Fury there had neither her moves nor her two guns.
    - New in 0.3.5b: Uroboros Aheri: less health, her cores come out after 20 seconds of
      waiting, breaking them takes a fifth of her health, and her slimes, tentacles and
      each break give ammo for a gun you carry (not only the one in your hands).
    - New in 0.3.5b: The boss Jill: one in three of her attacks carries on through
      gunfire, and hits after the first during one attack do less and less (her aimed
      shots at you are hurt in full). She can no longer be caught and saved as in the
      story.
    - New in 0.3.5b: Split-screen co-op: each player gets their own shop and upgrade
      screens again on PCs where the mod could not see player 2's controller.
    - New in 0.3.5a: on a PC whose graphics refuse the mod's start-up check of Direct3D,
      the Rogue menu's own look and the HUD come up through the game's own device;
      before, the menu looked like the game's plain one and nothing of the mod drew.
    - New in 0.3.5a: Uroboros Aheri finished with the rocket launcher no longer crashes
      the game after her death: her death counts at once and the arena ends as after any
      other kill.
    - New in 0.3.5a: split-screen co-op: player 2's guns keep their rarity and bonuses.
      At an arena's end they were checked against player 1's inventory, and the ones
      player 1 had none of went back to plain guns.
    - New in 0.3.5a: Enhanced Movement: put its download, as it comes, into
      RogueMercenaries\mods\Enhanced Movement, nothing else. The first start unpacks it;
      from the next one it runs. MOD SETTINGS says ENHANCED MOVEMENT RUNNING, or what is
      missing and the one thing to do.
    - New in 0.3.5a: CREDITS: Nutelcio and Knabsi join WITH PERMISSION.
    - A rocket launcher, once bought, comes back at the start of every arena (into the
      storage if your grid is full). Selling it gives it up for good.
    - What does not fit in your nine cells waits in the storage of ORGANIZE INVENTORY.
      ORGANIZE INVENTORY marks a weapon waiting in storage. Select that row for its
      name. The shop also shows where a weapon will go when your grid is full.
    - New in 0.2.7: every arena plays another of the game's battle tracks; the Mercenaries
      theme comes round now and then. "music_rotation": false in adapter.json keeps the
      theme in every arena. The arena's time no longer runs while the game is paused.
    - New in 0.2.71: the "recharge flamethrower" prompt (in Public Assembly's three-storey
      house) no longer takes your flamethrower away. The fat Majini (Mines, Prison), the
      tribal big Majini (Village, Ruins), the Gatling Majini and the megaphone Majini
      come with their health from the game's own Mercenaries, not a Majini's.
    - New in 0.2.72: Ada has no bow any more. Her Red Dress starts with a rare PSG-1
      (rifles hit 40 percent harder), and her supply perk, now Machine Pistol, gives a
      VZ61 and 60 rounds.
    - New in 0.3.0, Safari Chris (Mine Layer): only grenades become proximity bombs, from
      drops, chests, the shop, rewards and perks alike; ammo and herbs stay. Bombs stack to
      10, one more comes every 8 kills, they hit 50 percent harder with a wider blast, and
      a bomb's kill is his. His guns deal 25 percent less, and explosions hurt him half.
    - New in 0.3.0: Shock and Cryo go off more often on the slow guns (the longbow, the
      magnums, the bolt rifles), Shock arcs further and harder, and a kill with a Cryo gun
      may freeze each enemy around it (more often with Absolute Zero).
    - New in 0.3.0: after Uroboros Wesker, the next stage comes (it never loaded).
    - New in 0.3.0a: Battle Suit Jill's Twin Fury fires real bullets from her two guns,
      each hitting the first enemy in its line.
    - New in 0.3.0a: the SHOP's upgrades also make a gun fire faster, and the H&K P8, MP5,
      Lightning Hawk, M29 and M500 shoot through more enemies, as far as the game's own
      levels go.
    - New in 0.3.0a: elite enemies, once you have beaten Uroboros Wesker. Now and then an
      enemy carries an element, glows with it and has a trick of its own to watch for.
      An elite's kill pays twice the supplies.
    - New in 0.3.0a: Chris's Iron Grip and Ada's Grapple Gun throw off every grab at once,
      the chainsaw Majini's and the big axe men's included.
    - New in 0.3.0a: move speed bonuses (Excella's Ambition) make you walk and run faster
      for real, and a Cryo elite's chill slows you.
    - New in 0.3.0a: Tribal Sheva's Quiver heals on kills only (the longbow takes no ammo
      item, so the arrows it handed out did nothing).
    - New in 0.3.0a: your progress is saved without the short pause each save made.
    - New in 0.3.0a: the town's women Majini (Public Assembly) burn, freeze, stagger and
      fly from the elements and the flamethrower like the men.
    - New in 0.3.0a: a head your shot bursts is always a kill: the Majini no longer grows
      a Plaga from it and fights on.
    - Dying or beating the run's last boss ends the run and banks your Credits.

TWO PLAYERS (SPLIT SCREEN) - NEW IN ALPHA.28, MADE PLAYABLE IN ALPHA.29 AND ALPHA.30
  Two players on one PC, the screen split in two: the game's own split screen. Player 2
  needs a controller; player 1 can use the keyboard or another controller.
  In the mod's menu set PLAYERS to 2. PLAYER 1 and PLAYER 2 each open the CHARACTERS
  and SKINS screens for that player (an outfit in red is the other player's costume
  slot, which a mod outfit cannot share), and PERKS asks whose perks first. Then
  START RUN. With two controllers connected, the controller that confirms START RUN
  takes player 1. The other controller takes player 2. Starting on the keyboard
  assigns the connected controller to player 2. If the game opens its split-screen
  lobby, player 2 presses START to join and both players press Ready.
  Player 1 plays on the top half, player 2 on the bottom half.
    - Each player has their own character, skin build, perks, weapons, inventory and
      health. The supplies are shared.
    - An arena has twice a solo one's enemies, half again as many at once, and a boss has
      more health.
    - Each player's skin special uses their own controller (LB+RB, both sticks).
      Their half shows their own combat stats and active effects. The divider shows
      the arena, enemies left, time, grade and shared supplies. Keys appear once
      there, or on the individual half when just one player needs them.
    - A player who is dying (crawling) can still be helped up by the other, the game's
      way. A player who dies stays down until the next arena, which they start with half
      their health; the other plays on (moving, aiming, weapon rings and inventory). The
      run ends when both have fallen.
    - A chest is the nearest player's. The enemies are shared evenly between the two of
      you (new in 0.2.6): each comes for the player who has fewer, from near them.
    - Leon and Ada have their own names on the weapon rings and in the inventory.
    - New in 0.2.7: each player's rewards and SHOP offer other guns, perks and items than
      the other player's (the heal, the reroll and an upgrade of your own gun aside).
    - Between arenas each player has their own screens at once (new in 0.2.6): player 1's
      in the top half, player 2's in the bottom half, each on their own controller (the
      keyboard works player 1's). Without a controller for player 2 the screens take turns
      in the top half. NEXT ROUTE is a vote: the same pick goes, different picks one of
      the two at random.
    - In ORGANIZE INVENTORY, pick a cell and then its destination to move or swap.
      Use MOVE TO STORAGE to keep an item for later or SELL to receive supplies.
      Both couch players can use the run's storage. Choose a stored item and then
      TAKE FROM STORAGE to return it to your inventory. A stored gun keeps its rounds.
    - Each player's flamethrower shows its element's colours, and each player's sniper
      rifle has its scope on their own controller (right stick click while aiming).
    - The lobby, when it appears, only does so before the first arena. After the run the
      game goes back to the Play menu with the run's results.
    - An interrupted two-player run (the game closed or a match quit) is saved like a
      solo one: CONTINUE RUN shows the lobby again, player 2 presses START to join, both
      press Ready, and the arena that was left starts again with each player's items.

KNOWN ISSUES (ALPHA)
  - Memory: Resident Evil 5 runs in 2 GB of memory. Big costume mods on the campaign's
    maps can fill it, and the game stops with "ERR08 : Memory overrun". Suggested: the
    community's 4GB Patch by NTCore (https://ntcore.com/4gb-patch, not made by us)
    applied to re5dx9.exe lets the game use 4 GB on 64-bit Windows. It keeps a backup of
    the exe. Steam's "Verify integrity of game files" undoes it; Rogue Mercenaries works
    with it or without it. Its log says which (adapter.log: "memory: the game may use
    ... MB"). With it (and always on the Steam Deck), the mod also gives the game's
    memory for loaded files 360 MB instead of 210 MB: a run loads more than the game's
    own Mercenaries does. When that memory is full all the same (split screen without
    the patch comes close to 210 MB), the mod adds 16 MB to it at a time (128 MB at most
    without the patch, 256 MB with it) where the game would stop with "inflate: ??? : -2".
  - The mod does not need the Extra Content DLC or The Mercenaries unlocked, but it has
    only been played on one full save, with those simulated for the rest. If "Rogue
    Mercenaries" shows at the top right but something is missing, send your logs.
  - New in 0.2.1: ENDLESS (it has had one short test run: please report what goes wrong
    deep into one) and Popokarimu as an alternate boss of arena 4.
  - Two players (split screen) is new and has had one short session with two real
    controllers: please report what goes wrong.
  - Uroboros Aheri (Excella, on the Bridge Deck), one of the alternate bosses of arena 8,
    may not be beatable yet: pick another boss there.
  - New in 0.2.6, harder bosses: Jill (more health, attacks from any distance, kicks up
    close, dodges your aim, flinches only from explosions), Wesker (gets back up twice,
    calling in enemies each time) and Uroboros Wesker (more health, rage, his second form
    when he first falls). Please report a fight that cannot be won or never ends.
  - The campaign areas' ladders can be climbed since this version (before, they were
    only scenery, and Factory Floor was left out of the runs for it). If a ladder still
    ignores you, please report the arena.
  - An enemy that stands far away out of sight while nothing dies is moved nearer
    after a while (never where you can see it). The last enemy of an arena is pulled
    nearer twice at most; if it is still not found, it is finished and the arena ends.
  - The Play menu row only shows with Latin-alphabet game languages. With Japanese,
    Chinese or Russian text, go to The Mercenaries > Solo, press F7 and start the run there.
  - Trainers: cheats that freeze or change the character, the stage, the Mercenaries
    timer, kills or score, health or the inventory fight the mod, which sets those itself
    during a run. Turn them off before a run (a trainer's saved settings come back when it
    starts), and use the mod's skins instead of a character swap.

WHEN SOMETHING BREAKS
  If a console window says "res = 1, err = 0x0000007e" when starting the game,
  RE5's original Steam launcher can print this even after successfully starting the game.
  On Windows, you can bypass that launcher:
    1. In Steam, right-click Resident Evil 5 > Manage > Browse local files. Copy the
       full path to re5dx9.exe from that folder.
    2. Right-click Resident Evil 5 > Properties > General > Launch Options. Put the
       path in double quotes, then a space and %COMMAND%, for example:
       "C:\Games\SteamLibrary\steamapps\common\Resident Evil 5\re5dx9.exe" %COMMAND%
       Use your actual path. If you already use launch options, save them before changing
       anything; other launch commands may need to be combined with this one.
    3. Close Properties and launch through Steam. To undo this, remove the line or
       restore your previous launch options. Leave the game executables named as they are.
  This addresses the console message; if the game itself still fails to start, send logs.
  If "Rogue Mercenaries" never shows at the top right of the game, check that dinput8.dll
  is still in the game folder: an antivirus may have removed it (it hooks the game, which
  looks suspicious). If it is gone, allow it and run Install.bat again.
  If the game stops with "inflate: incorrect data check", one of the game's files is
  damaged: in Steam, right-click Resident Evil 5, Properties, Installed Files, "Verify
  integrity of game files". If it happens again, send your logs: they list the archives
  the game was reading and check each one. "inflate: ??? : -2" is not a damaged file:
  the game ran out of memory for loaded files and the mod could not add more (see KNOWN
  ISSUES, Memory); send your logs.
  Please send:
    - what you were doing, the character and skin, and the stage;
    - rogue-mercenaries-bug-report.zip: MOD SETTINGS > MAKE A BUG REPORT makes it and
      opens its folder (the RUN card's row makes it too and says where). Without the
      game: the folder %LOCALAPPDATA%\RogueMercenaries\logs (paste that path into
      Explorer's address bar, then zip the folder). adapter.log has the details; after a
      crash also send adapter.prev.log.

START OVER
  Your progress is in %LOCALAPPDATA%\RogueMercenaries\profile.json. Delete that file
  (with the game closed) to start again from the first 4-arena run, with everything
  locked.

UNINSTALL
  Double-click Uninstall.bat (in this folder, or in the game folder's RogueMercenaries
  folder). It removes exactly what was installed. If another mod's dinput8.dll was there
  before, the uninstaller puts it back. It asks before deleting your progress and logs.
  Costume mods you put in RogueMercenaries\mods stay; delete that folder yourself.
  Optional: Steam > Resident Evil 5 > Properties > Installed Files > Verify integrity.

LICENSES
  The mod uses MinHook, Dear ImGui and nlohmann/json; their licenses are in "licenses".
  It opens RAR downloads with UnRAR (by Alexander Roshal) and 7z downloads with the LZMA
  SDK (by Igor Pavlov, public domain); their notes are in "licenses" too. UnRAR source
  code may be used in any software to handle RAR archives without limitations free of
  charge, but cannot be used to develop RAR (WinRAR) compatible archiver and to re-create
  RAR compression algorithm, which is proprietary. Distribution of modified UnRAR source
  code in separate form or as a part of other software is permitted, provided that full
  text of this paragraph, starting from "UnRAR source code" words, is included in
  license, or in documentation if license is not available, and in source code comments
  of resulting package.
  The menus' fonts, Anton and Barlow Condensed, are free under the SIL Open Font License;
  their licenses are beside them in RogueMercenaries\configs\fonts.
  The Merchant's and the announcer's voices were made with Kokoro-82M (Apache License
  2.0); no actor was copied. The Merchant (RE4)'s ten lines are Capcom's, from Resident
  Evil 4; The Duke's are Capcom's, from Resident Evil Village, and The Merchant (RE4R)'s
  from the Resident Evil 4 remake. No other file of those games is in this package.
  The six cue sounds (RogueMercenaries\sounds\cues) are Capcom's, from Resident Evil 5.
