# RE5 motion lists by name

Made by `scripts/motion_names.py` from the "Animation (.lmt) List, post your findings!" thread (invisionfree RE4/RE5
modding forum, 2011-2013; saved from the Wayback Machine 2026-12-12 into `re5-tools/animation/Animation lmt List
(Wayback)/`) and the game's own lists. Names are the posters' (credited per list), kept as they wrote them, guesses
and all; ids and frames are read from the game.

**id** is the motion's slot in its list: the motion id's low byte (`slot << 8 | index`, research/re5-engine-map.md
"Motion id"). The thread's number n is the n-th *used* slot, so the "0x09 + number" rule for the player's action
lists holds only up to their first gap (pl03action: numbers 1-19, ids 0x0A-0x1C; number 20 is 0x1F). **frames** at
60 a second.

Only page 1 (40 posts) and the last page of the thread were archived: the posts in between (Sheva's list was
promised there) are lost.

| list | archive | slots | used | thread's count |
|---|---|---|---|---|
| pl03action | uPl03WeskerCos1.arc | 241 | 118 | 118 |
| em80 | uEm80.arc | 232 | 98 | 98 |
| pl00action | s100.arc | 256 | 111 | 111 |
| pl00damage | s500.arc | 102 | 32 | 25 |
| pl02action | uPl02JillCos1.arc | 234 | 108 | 108 |
| em84atk | uEm84.arc | 63 | 29 | 29 |
| em84act | uEm84.arc | 124 | 37 | 37 |
| em83dmg | uEm83.arc | 39 | 28 | 28 |
| em20 | uEm20.arc | 143 | 43 | 43 |
| pl00wp22 | uWp22.arc | 116 | 52 | 52 |
| pl00wp02 | s202.arc | 116 | 49 | 49 |
| wp05 | uWp05.arc | 25 | 6 | 6 |
| pl01wp05 | uWp05.arc | 116 | 49 | 40 |
| pl00wp0a | uWp0a.arc | 116 | 5 | 5 |
| pl00wp0d | uWp0d.arc | 116 | 51 | 37 |

## pl03action: Player Wesker's animations

`pawn\pl\pl00\motion\pl03action` in uPl03WeskerCos1.arc. wilsonso, 2011-01-27; Arkanus (2011-01-27): Playable Wesker: the unknowns checked.

| # | id | frames | name | Arkanus |
|---|---|---|---|---|
| 1 | 0x0A | 96 | Panther Fang |  |
| 2 | 0x0B | 121 | Tiger Uppercut |  |
| 3 | 0x0C | 96 | Help Attack | Ram horn (help melee) |
| 4 | 0x0D | 144 | Windfall |  |
| 5 | 0x0E | 172 | Rhino Charge |  |
| 6 | 0x0F | 181 | Ghost Butterfly |  |
| 7 | 0x10 | 91 | Mustang Kick |  |
| 8 | 0x11 | 106 | Jaguar Kick |  |
| 9 | 0x12 | 104 | Cobra Strike |  |
| 10 | 0x13 | 71 | Knife Attack 1 | Stab a Bui Kichwa when it grabs the partner (horitzontal stab) |
| 11 | 0x14 | 164 | Heart Stab | Licker heart stab |
| 12 | 0x15 | 66 | Knife Attack 2 | Stab a Bui Kichwa when it grabs the partner (vertical stab) |
| 13 | 0x16 | 82 | Dash (Start) |  |
| 14 | 0x17 | 18 | Dashing |  |
| 15 | 0x18 | 87 | Dash (Stop) |  |
| 16 | 0x19 | 111 | Dash (Knee) |  |
| 17 | 0x1A | 29 | Dash Turn Right |  |
| 18 | 0x1B | 31 | Dash Turn Left |  |
| 19 | 0x1C | 72 | Dash Turn Back |  |
| 20 | 0x1F | 42 | Duck (Start) |  |
| 21 | 0x20 | 50 | Duck |  |
| 22 | 0x21 | 40 | Duck (Get Up) |  |
| 23 | 0x22 | 82 | Dodge (roll forward) |  |
| 24 | 0x23 | 78 | Dodge (roll left) |  |
| 25 | 0x24 | 78 | Dodge (roll right) |  |
| 26 | 0x25 | 69 | Dodge (roll backward) |  |
| 27 | 0x31 | 55 | Discard Something? | Discard an item |
| 28 | 0x32 | 80 | Put Down Rocket Launcher? | Put down the lantern |
| 29 | 0x33 | 84 | Pick Up Rocket Launcher? | Pick up the lantern |
| 30 | 0x34 | 70 | Pick up item from the ground |  |
| 31 | 0x36 | 70 | Take item |  |
| 32 | 0x39 | 60 | Give partner item not equipped |  |
| 33 | 0x3B | 48 | Equip / put back grenade |  |
| 34 | 0x46 | 71 | Jump across a barrier |  |
| 35 | 0x4A | 75 | Climb up a barrier |  |
| 36 | 0x4B | 72 | Jump down a little bit |  |
| 37 | 0x4C | 114 | Climb up a stage |  |
| 38 | 0x4D | 162 | Jump Down (Start) |  |
| 39 | 0x4E | 46 | Jump Down (Land) |  |
| 40 | 0x4F | 155 | Jump across a gap (start) |  |
| 41 | 0x50 | 29 | Jump across a gap (land) |  |
| 42 | 0x51 | 72 | Get on the boat (stand) |  |
| 43 | 0x53 | 155 | Jump from the boat |  |
| 44 | 0x64 | 60 | Sitting on the boat 1 |  |
| 45 | 0x65 | 60 | Sitting on the boat 2 |  |
| 46 | 0x66 | 61 | Sitting on the boat 3 |  |
| 47 | 0x67 | 60 | Sitting on the boat 4 |  |
| 48 | 0x68 | 60 | Sitting on the boat 5 |  |
| 49 | 0x69 | 100 | Pick up item from the ground? | Pick up an item from the ground, in front of him. Maybe a discarded animation? |
| 50 | 0x6E | 120 | Fall and grab |  |
| 51 | 0x70 | 388 | Grabbing the edge |  |
| 52 | 0x71 | 251 | Climb up from cliff (helped by partner) |  |
| 53 | 0x72 | 196 | Pull up partner |  |
| 54 | 0x73 | 261 | Fall down from cliff |  |
| 55 | 0x74 | 306 | Climb up from cliff (on your own) |  |
| 56 | 0x78 | 150 | Ready (start) |  |
| 57 | 0x79 | 210 | Ready (waiting for partner) |  |
| 58 | 0x7D | 180 | Standing (idle) |  |
| 59 | 0x7E | 500 | Standing (normal) |  |
| 60 | 0x7F | 1 | Standing (normal) (longer) |  |
| 61 | 0x82 | 36 | Come On |  |
| 62 | 0x83 | 41 | Go |  |
| 63 | 0x84 | 46 | Nod |  |
| 64 | 0x85 | 58 | Shake Head |  |
| 65 | 0x86 | 54 | Ask partner to pick up |  |
| 66 | 0x87 | 45 | Wait |  |
| 67 | 0x99 | 20 | Quick 180 Turn (Anti-clockwise) |  |
| 68 | 0x9A | 20 | Quick 180 Turn (Clockwise) |  |
| 69 | 0x9B | 20 | Against Wall (Right) |  |
| 70 | 0x9C | 20 | Leave Wall (Right) |  |
| 71 | 0x9D | 20 | Against Wall (Left) |  |
| 72 | 0x9E | 20 | Leave Wall (Left) |  |
| 73 | 0xA0 | 32 | Take Cover (Start) |  |
| 74 | 0xA1 | 100 | Taking Cover |  |
| 75 | 0xA2 | 33 | Take cover (get up) |  |
| 76 | 0xA3 | 70 | Crouch and turn left |  |
| 77 | 0xA4 | 70 | Crouch and turn right |  |
| 78 | 0xA5 | 40 | Crouch and change small weapon |  |
| 79 | 0xA6 | 46 | Crouch and change large weapon |  |
| 80 | 0xA7 | 48 | Crouch and discard |  |
| 81 | 0xA8 | 90 | Crouch and heal? |  |
| 82 | 0xAA | 60 | Crouch and give? |  |
| 83 | 0xAB | 120 | Crouch and eat egg |  |
| 84 | 0xAC | 180 | Crouch and idle |  |
| 85 | 0xAD | 44 | Crouch and come on |  |
| 86 | 0xAE | 54 | Crouch and go |  |
| 87 | 0xB0 | 46 | Crouch and wait |  |
| 88 | 0xB4 | 240 | Idle |  |
| 89 | 0xB5 | 180 | Stand still |  |
| 90 | 0xB6 | 320 | Look around |  |
| 91 | 0xB7 | 526 | Look around + relax |  |
| 92 | 0xBA | 523 | Relax |  |
| 93 | 0xBB | 150 | Clean Dust |  |
| 94 | 0xBC | 140 | Taunt |  |
| 95 | 0xBE | 55 | Discard Something? | Discard an item |
| 96 | 0xC3 | 187 | Thumbs Up |  |
| 97 | 0xC4 | 215 | Point Forward |  |
| 98 | 0xC6 | 581 | Shaking right hand |  |
| 99 | 0xC8 | 80 | Put down flame thrower |  |
| 100 | 0xC9 | 80 | Pickup flame thrower |  |
| 101 | 0xCA | 68 | Place flame thrower |  |
| 102 | 0xCB | 80 | Pick flame thrower |  |
| 103 | 0xCC | 80 | Put down lantern |  |
| 104 | 0xCD | 80 | Pick up lantern |  |
| 105 | 0xCE | 80 | Turn something |  |
| 106 | 0xCF | 80 | Give partner equipped item |  |
| 107 | 0xD0 | 60 | Put down something? | Pick up an item |
| 108 | 0xD1 | 120 | Eat Egg |  |
| 109 | 0xD2 | 180 | Dying | Pain after eating a rotten egg |
| 110 | 0xD3 | 60 | Put down something? | Pick up an item |
| 111 | 0xD4 | 30 | Bow Down Quickly? | Crouch very fast. Maybe this is an action from a QTE? |
| 112 | 0xD5 | 20 | Heal partner? | Grab an item in front of him. |
| 113 | 0xE0 | 170 | Insert Rocket (w/ Partner) |  |
| 114 | 0xE6 | 171 | Insert Rocket (Alone) |  |
| 115 | 0xE7 | 171 | Rescued (enough health) |  |
| 116 | 0xE8 | 171 | Rescue partner |  |
| 117 | 0xE9 | 171 | Rescued (little health) |  |
| 118 | 0xF0 | 36 | Take handgun |  |

## em80: Boss Wesker's animations

`pawn\em\em80\motion\em80` in uEm80.arc. wilsonso, 2011-01-27; Theumer115 (2013-09-08): em80: Superjump (about LIN Wesker's em80 in that post).

| # | id | frames | name | Theumer115 |
|---|---|---|---|---|
| 1 | 0x00 | 177 | Stand Still |  |
| 2 | 0x01 | 71 | Stand Still |  |
| 3 | 0x02 | 130 | Lying on the ground (face up) |  |
| 4 | 0x03 | 100 | Lying on the ground (face down) |  |
| 5 | 0x04 | 76 | Walking forward (slowly) |  |
| 6 | 0x05 | 59 | Walking forward (faster) |  |
| 7 | 0x06 | 66 | Fall back |  |
| 8 | 0x07 | 81 | Walk to right |  |
| 9 | 0x08 | 81 | Walk to left |  |
| 10 | 0x09 | 177 | Stand Still |  |
| 11 | 0x0A | 66 | Walking forward (bugged) |  |
| 12 | 0x0C | 51 | Quick 180 Turn |  |
| 13 | 0x0D | 101 | Get up from ground (face up) |  |
| 14 | 0x0E | 128 | Get up from ground (face down) |  |
| 15 | 0x0F | 14 | Jump down (start) |  |
| 16 | 0x10 | 71 | Jump down |  |
| 17 | 0x11 | 56 | Jump down (land) |  |
| 18 | 0x12 | 81 | Jump forward? |  |
| 19 | 0x13 | 70 | Dodge (right) (in front) |  |
| 20 | 0x14 | 67 | Dodge (left) (in front) |  |
| 21 | 0x15 | 67 | Dodge (right) (from back) |  |
| 22 | 0x16 | 59 | Dodge (left) (from back) |  |
| 23 | 0x17 | 57 | Dodge (down) |  |
| 24 | 0x18 | 71 | Dodge (up) |  |
| 25 | 0x19 | 67 | Dodge (right & down) |  |
| 26 | 0x1A | 71 | Jump forward? |  |
| 27 | 0x1B | 84 | Dash (start) |  |
| 28 | 0x1C | 18 | Dashing |  |
| 29 | 0x1D | 29 | Dash (turn right) |  |
| 30 | 0x1E | 31 | Dash (turn left) |  |
| 31 | 0x1F | 72 | Dash (turn back) |  |
| 32 | 0x20 | 130 | Dash (stop) |  |
| 33 | 0x22 | 231 | Kick + Cobra Strike |  |
| 34 | 0x23 | 144 | Kick + Counter-attacked |  |
| 35 | 0x24 | 153 | Kick + ? |  |
| 36 | 0x25 | 88 | Quick 180 Turn + Attack? |  |
| 37 | 0x26 | 83 | Qucik 180 Turn + ? |  |
| 38 | 0x27 | 60 | Idle? |  |
| 39 | 0x28 | 60 | Idle? |  |
| 40 | 0x29 | 81 | Idle? | Superjump |
| 41 | 0x2A | 81 | Long Jump? |  |
| 42 | 0x2B | 81 | Jaguar Kick |  |
| 43 | 0x2C | 142 | Successive Kick |  |
| 44 | 0x2D | 122 | Quick Get Up |  |
| 45 | 0x2E | 30 | Idle? |  |
| 46 | 0x2F | 30 | Idle? |  |
| 47 | 0x64 | 83 | Being attacked by melee (chest) (start) |  |
| 48 | 0x65 | 39 | Being attacked by melee (chest) |  |
| 49 | 0x66 | 126 | Being attacked by melee (right hand) |  |
| 50 | 0x67 | 119 | Being attacked by melee (left hand) |  |
| 51 | 0x68 | 133 | Being attacked by melee (head) |  |
| 52 | 0x69 | 101 | Being attacked by gun (back) (start) |  |
| 53 | 0x6A | 79 | Being attacked by gun (back) |  |
| 54 | 0x6B | 87 | Being attacked by gun 1 |  |
| 55 | 0x6C | 146 | Being attacked by gun 2 |  |
| 56 | 0x6D | 153 | Being attacked by gun 3 |  |
| 57 | 0x6E | 150 | Being grabbed (start) |  |
| 58 | 0x6F | 51 | Being grabbed |  |
| 59 | 0x70 | 130 | Release from being grabbed |  |
| 60 | 0x71 | 415 | Being Injected |  |
| 61 | 0x72 | 101 | Too much damage and get down 1 |  |
| 62 | 0x73 | 110 | Get down |  |
| 63 | 0x74 | 123 | Guard |  |
| 64 | 0x75 | 148 | Get up |  |
| 65 | 0x76 | 123 | Being attacked by melee (back) |  |
| 66 | 0x77 | 374 | Too much damage and get down 2 |  |
| 67 | 0xC8 | 73 | Windfall |  |
| 68 | 0xC9 | 106 | Mustang Kick |  |
| 69 | 0xCA | 78 | Back Kick |  |
| 70 | 0xCB | 41 | Take Samurai Edge |  |
| 71 | 0xCC | 110 | Holding Samurai Edge |  |
| 72 | 0xCD | 30 | Shooting |  |
| 73 | 0xCE | 68 | Put back Samurai Edge |  |
| 74 | 0xCF | 141 | Rhino Charge (being dodged 1) |  |
| 75 | 0xD0 | 141 | Rhino Charge (being dodged 2) |  |
| 76 | 0xD1 | 866 | Rhino Charge |  |
| 77 | 0xD2 | 91 | Being Hit (Combo 1) |  |
| 78 | 0xD3 | 91 | Being Hit (Combo 2) |  |
| 79 | 0xD4 | 85 | Being Hit (Combo 3) |  |
| 80 | 0xD5 | 85 | Being Hit (Combo 4) |  |
| 81 | 0xD6 | 252 | Being Hit (Combo 5) |  |
| 82 | 0xD7 | 581 | Grab a rocket |  |
| 83 | 0xD8 | 701 | Too much damage and get down (by rocket launcher) |  |
| 84 | 0xD9 | 76 | Recover from damage? |  |
| 85 | 0xDA | 141 | Fail to grab |  |
| 86 | 0xDB | 523 | Grabbing |  |
| 87 | 0xDC | 283 | Grabbing and the player escapes? |  |
| 88 | 0xDD | 217 | Grabbing (finish) |  |
| 89 | 0xDE | 97 | Hurricane Kick |  |
| 90 | 0xDF | 91 | After the windfall? |  |
| 91 | 0xE0 | 71 | Fly? |  |
| 92 | 0xE1 | 539 | Pick up a rocket |  |
| 93 | 0xE2 | 201 | Throw a rocket |  |
| 94 | 0xE3 | 146 | 180 Turn and finding something |  |
| 95 | 0xE4 | 146 | Rhino Charge (being dodged 3) |  |
| 96 | 0xE5 | 146 | Rhino Charge (being dodged 4) |  |
| 97 | 0xE6 | 220 | Rhino Charge (being dodged 5) |  |
| 98 | 0xE7 | 319 | Too much damage and lie on the ground |  |

## pl00action: Chris Redfield (pl00action)

`pawn\pl\pl00\motion\pl00action` in s100.arc. Arkanus, 2011-01-27; Rubening (2011-01-27): Playable Chris, the first list.

| # | id | frames | name | Rubening |
|---|---|---|---|---|
| 1 | 0x0A | 86 | Hook | Hook (arm melee) |
| 2 | 0x0B | 85 | Uppercut | Uppercut (leg melee) |
| 3 | 0x0C | 131 | Hammer blow (help melee) | help partner melee |
| 4 | 0x0D | 100 | Stomp | Stomp (Melee when majini is on ground) |
| 5 | 0x0E | 201 | Backhand | Back Hand (melee finish B ) |
| 6 | 0x0F | 155 | Haymaker | Haymaker (melee finish A) |
| 7 | 0x10 | 176 | Neckbreacker | Neck Break (leg melee from back) |
| 8 | 0x11 | 81 | Kick | Kick (arm melee from back) |
| 9 | 0x12 | 110 | Straight | Straight Punch (head melee) |
| 10 | 0x13 | 71 | Help stab against a Bui Kichwa/Licker grab (horitzontal stab) | Knife cut help partner melee ( against licker or las plagas) |
| 11 | 0x14 | 164 | Licker heart stab | heart - knifestab (used against licker) |
| 12 | 0x15 | 66 | Help stab against a Bui Kichwa/Licker grab (vertical stab) | knife cut2 help partner melee( against licker or las plagas) |
| 13 | 0x1D | 281 | Wesker breaks Chris' neck in the plane (failed QTE in the airplane, in chapter 6-3 when Wesker is at the ceiling and jumps over Chris) | damage animation from majinis when you do NeckBreak against them |
| 14 | 0x1F | 42 | Get down to dodge something (QTE in 3-3?) | crouch 1 |
| 15 | 0x20 | 50 | Crouching after getting down | crouch 2 |
| 16 | 0x21 | 40 | Stand up after dodging | quick crouch |
| 17 | 0x22 | 82 | Dodge roll (forward) | dodge-rolling forward/jump through a window with glass |
| 18 | 0x23 | 78 | Dodge roll (left) | dodge-rolling left |
| 19 | 0x24 | 78 | Dodge roll (right) | dodge-rolling right |
| 20 | 0x25 | 69 | Dodge roll (backward) | dodge-rolling back |
| 21 | 0x31 | 55 | Discard an item | discard item(ending move) |
| 22 | 0x32 | 80 | Put down the lantern | put down a item(LTD or RPG) on ground |
| 23 | 0x33 | 84 | Pick up the lantern | put down or take(i dont know) a item(LTD or rpG) on ground |
| 24 | 0x34 | 70 | Pick up an item from the ground | take a item from down of you. |
| 25 | 0x36 | 70 | Grab an item in front of him. | take a item from front of you with left hand. |
| 26 | 0x39 | 60 | Give partner the equipped item | take a item from front of you with right hand. |
| 27 | 0x3B | 48 | Equip / put back an item (except a weapon) | take a item from ur inventory. |
| 28 | 0x46 | 71 | Jump over a short obstacle | jumping (example: a window without glass) |
| 29 | 0x4A | 75 | Jump down from a short place | dropping from a platform |
| 30 | 0x4B | 72 | Jump down from a high place | jumping obstacle |
| 31 | 0x4C | 114 | Climb up | climbing |
| 32 | 0x4D | 162 | Jump down from a high place (stays in the air for a few seconds) | dropping from very high |
| 33 | 0x4E | 46 | Landing after a jump | reaching ground at falling from very high |
| 34 | 0x4F | 155 | Jump over a gap (stays in the air) | jump forward to a platform |
| 35 | 0x50 | 29 | Landing after jump over a gap | reaching the platform after the jump forward. |
| 36 | 0x53 | 155 | Same as 34 | jump on the boat |
| 37 | 0x64 | 60 | Sitting (hovercraft) | sitted down on the boat |
| 38 | 0x65 | 60 | Using the turbo (hovercraft) | sitted down on the boat2 |
| 39 | 0x66 | 61 | Using the brake (hovercraft) | sitted down on the boat3 |
| 40 | 0x67 | 60 | Turning right (hovercraft) | sitted down on the boat4 |
| 41 | 0x68 | 60 | Turning left (hovercraft) | sitted down on the boat5 |
| 42 | 0x69 | 100 | Pick up an item from the ground, in front of him. | step forward and taking something from ground. |
| 43 | 0x6E | 120 | Fall and grabbing the edge (fight against Popokarim) | Being eaten by an alligator.+ AUUUUG sound:D |
| 44 | 0x70 | 388 | Grabbing the edge with one hand (fight against Popokarim) | waiting for partner help before falling |
| 45 | 0x71 | 251 | Climb up from a cliff helped by partner (fight against Popokarim) | helped by partner on climbing. |
| 46 | 0x72 | 196 | Pull up partner (fight against Popokarim) | Helping your partner to climb. |
| 47 | 0x73 | 261 | Fall down from  a cliff (fight against Popokarim) | vacuum drop + Scream IUAAAAHG xDD |
| 48 | 0x74 | 306 | Climb up from a cliff on your own (fight against Popokarim) | Climbing without help. |
| 49 | 0x78 | 150 | Positionating at the door (end of a stage) | 180 degree turn , waiting partner at the (partner-action)door (of each level) |
| 50 | 0x79 | 210 | Waiting partner at the door (end of a stage) | waiting at the (partner-action) door, for partner to be ready to next level. |
| 51 | 0x7D | 180 | Standing | waiting at the ................2 |
| 52 | 0x7E | 500 | Standing (normal or with an item) | no action... stuck like a statue for 4 seconds ( face really angry) |
| 53 | 0x7F | 1 | Same as 52 | no action really.. |
| 54 | 0x82 | 36 | "Cover" command | "come on" gesture |
| 55 | 0x83 | 41 | "Attack" command | "GO!" gesture |
| 56 | 0x84 | 46 | "Thanks" command | "yes" with the head |
| 57 | 0x85 | 58 | Shake head | "NO" with the head |
| 58 | 0x86 | 54 | "You grab it" command | "you grab it/take it order" gesture |
| 59 | 0x87 | 45 | "Wait" command | "WAIT" gesture |
| 60 | 0x99 | 20 | Quick turn (anti-clockwise) | fast turn left???(hiding?) |
| 61 | 0x9A | 20 | Quick turn (clockwise) | fast turn right???(hiding?) |
| 62 | 0x9B | 20 | Against wall (right) | very weird fast turn???(hiding?) |
| 63 | 0x9C | 20 | Leave wall after aiming (right) | fast turn(hiding?) |
| 64 | 0x9D | 20 | Leave wall to aim (left) | 180 degrees to left VERY VERY FAST(hiding?) |
| 65 | 0x9E | 20 | Against wall (left) | ANOTHER FAST TURN |
| 66 | 0xA0 | 32 | Get down (take cover command) | crouch 1 seconds |
| 67 | 0xA1 | 100 | Crouching (take cover command) | crouch 2 seconds |
| 68 | 0xA2 | 33 | Stand up (take cover command) | crouch 0.1 scond |
| 69 | 0xA3 | 70 | Turning left while crouching (take cover command) | crouch left |
| 70 | 0xA4 | 70 | Turning right while crouching (take cover command) | crouch right |
| 71 | 0xA5 | 40 | Change to the handgun while crouching (take cover command) | crouch + give ammo? |
| 72 | 0xA6 | 46 | Change to a two-handed weapon while crouching (take cover command) | crouch normal |
| 73 | 0xA7 | 48 | Change to an item while crouching (take cover command) | crouch + discard? |
| 74 | 0xA8 | 90 | Heal while crouching (take cover command) | crouch + use spray/herb |
| 75 | 0xAA | 60 | Give an item while crouching (take cover command) | crouch + grab a item or give a item |
| 76 | 0xAB | 120 | Eat an egg while crouching (take cover command) | crouch + eat a egg |
| 77 | 0xAC | 180 | Pain after eating a rotten egg while crouching (take cover command) | crouch + rotten egg stomacache effect |
| 78 | 0xAD | 44 | "Cover" command while crouching (take cover command) | crouch + "COME ON" gesture |
| 79 | 0xAE | 54 | "Attack" command while crouching (take cover command) | crouch + "GO" gesture |
| 80 | 0xB0 | 46 | "Wait" command while crouching (take cover command) | crouch + "WAIT" gesture |
| 81 | 0xB4 | 240 | Idle after some time standing | groing "idle mode" |
| 82 | 0xB5 | 180 | Same as 51 | idle |
| 83 | 0xB6 | 320 | Looking around (idle) | idle2 (taking a look at both sides with a smooth head movement with an angry face) |
| 84 | 0xB7 | 180 | Wipe the sweat from the forehead (idle) | idle3 (wiping his forehead with his arm) |
| 85 | 0xBA | 248 | Moving the arm (idle) | idle4 (warming his shoulders) |
| 86 | 0xBB | 150 | Cleaning the dust from the arm (idle) | idle5 (cleanning dust from his right arm) |
| 87 | 0xBC | 140 | Taunt | TAUNT |
| 88 | 0xBE | 55 | Discard an item | discarding |
| 89 | 0xC3 | 187 | Thumbs up (discarded animation for the idle moments?) | idle? |
| 90 | 0xC4 | 215 | Point forward (discarded animation for the idle moments?) | idle? |
| 91 | 0xC6 | 581 | Shaking left hand | (never seen this idle before) but he keeps looking everywhere.. |
| 92 | 0xC8 | 80 | Put down the Flamethrower on the ground | putting a proximity bomb on ground |
| 93 | 0xC9 | 80 | Pick up the Flamethrower from the ground | take a item from ground with both hands |
| 94 | 0xCA | 68 | Place the Flamethrower | drop a item somewhere(a table).. or maybe the flamethrower or ltd? |
| 95 | 0xCB | 80 | Pick the Flamethrower | grab a item from a table.. or maybe grab the flamethrower or ltd? |
| 96 | 0xCC | 80 | Put down the Rocket launcher (Hanger) | put that item on ground |
| 97 | 0xCD | 80 | Pick up the Rocket Launcher from the ground (Hanger) | grab it from ground |
| 98 | 0xCE | 80 | Take the Rocker Launcher from the showcase (Hanger) | grab it from the wall? |
| 99 | 0xCF | 80 | Give a rocket? (Hanger) | press a button? |
| 100 | 0xD0 | 60 | Put down a rocket (Hanger) | grab something from ground with one hand? |
| 101 | 0xD1 | 120 | Eat an egg | eat an egg |
| 102 | 0xD2 | 180 | Pain after eating a rotten egg | rotten egg effect (stomacache) |
| 103 | 0xD3 | 60 | Grab a rocket (Hanger) | grab something from ground with one hand? |
| 104 | 0xD4 | 30 | Crouch very fast. | very fast bow movement |
| 105 | 0xD5 | 20 | Give an item very fast. | get a item from the partner? |
| 106 | 0xE0 | 170 | Load the Rocket Launcher while partner is holding it (Hanger) | stab it and rotate it? |
| 107 | 0xE6 | 171 | Load the Rocket Launcher alone (Hanger) | rescue partner |
| 108 | 0xE7 | 171 | Ressuscitated by partner 1 | rescued |
| 109 | 0xE8 | 171 | Ressuscitate partner | rescue partner 2 |
| 110 | 0xE9 | 171 | Ressuscitated by partner 2 | rescued 2 |
| 111 | 0xFF | 180 | Looking down | idle/ waiting/stuck... |

## pl00damage: Chris's damage list (the first 25 of its 32)

`pawn\pl\pl00\motion\pl00damage` in s500.arc. Rubening, 2011-01-27.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 74 | majini hits you from forward |
| 2 | 0x01 | 160 | majini hits you from backward |
| 3 | 0x02 | 68 | getting hit by a thrown axe. |
| 4 | 0x03 | 160 | (blank in the post) |
| 5 | 0x04 | 76 | explosion drop from forward to backwards |
| 6 | 0x05 | 78 | explosion drop from backwards to forward |
| 7 | 0x06 | 92 | standing up from animation number5 (explosion) |
| 8 | 0x07 | 94 | standing up from animation number6 (explosion) |
| 9 | 0x08 | 300 | Dying |
| 10 | 0x09 | 110 | falling from backs |
| 11 | 0x0A | 96 | Unused damage anymation getting hit from the left side. |
| 12 | 0x0C | 102 | executioners AXE or Majini pipe great hit swing , spin jump!.(funny) |
| 13 | 0x0D | 102 | (blank in the post) |
| 14 | 0x0F | 116 | (blank in the post) |
| 15 | 0x10 | 74 | getting cover with arms over head from any explosion. |
| 16 | 0x11 | 135 | burning |
| 17 | 0x13 | 200 | getting crushed by axe or something.. |
| 18 | 0x14 | 160 | (bugged models after using this) |
| 19 | 0x15 | 165 | electric damage animation |
| 20 | 0x16 | 44 | (blank in the post) |
| 21 | 0x17 | 67 | (blank in the post) |
| 22 | 0x18 | 57 | flash grenade animation(blinded animation) |
| 23 | 0x19 | 379 | burning to die |
| 24 | 0x1A | 205 | (blank in the post) |
| 25 | 0x1E | 321 | Mega jump... i dont remmber exactly where this was... |

## pl02action: Jill (pl02action.lmt)

`pawn\pl\pl01\motion\pl02action` in uPl02JillCos1.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x0A | 101 | High kick |
| 2 | 0x0B | 78 | Roundhouse |
| 3 | 0x0C | 111 | Sweep kick |
| 4 | 0x0D | 164 | Flip kick |
| 5 | 0x0E | 227 | Head grab |
| 6 | 0x0F | 113 | Reverse roundhouse kick |
| 7 | 0x10 | 161 | DOuble knee drop |
| 8 | 0x11 | 161 | Tag team melee (forgot name) |
| 9 | 0x12 | 78 | Help partner when they're grabbed (double kick) |
| 10 | 0x13 | 61 | Save partner from licker tongue grab (knife slash) |
| 11 | 0x14 | 201 | Licker heart stab |
| 12 | 0x15 | 71 | Save partner from licker tongue grab? |
| 13 | 0x1D | 274 | Head grab (animation for majini) |
| 14 | 0x1F | 42 | Duck from stand up |
| 15 | 0x20 | 50 | Ducking (supposed to loop?) |
| 16 | 0x21 | 40 | Stand up from duck |
| 17 | 0x22 | 82 | Roll forward |
| 18 | 0x23 | 78 | Roll left |
| 19 | 0x24 | 78 | Roll right |
| 20 | 0x25 | 69 | Roll backwards |
| 21 | 0x31 | 55 | Drop item? |
| 22 | 0x32 | 80 | Drop down lantern? |
| 23 | 0x33 | 80 | Pick up lantern? |
| 24 | 0x34 | 70 | Pick up item from ground |
| 25 | 0x36 | 70 | Pick up item in front of player |
| 26 | 0x39 | 60 | Give item to player |
| 27 | 0x3B | 48 | Equip generic item (grenade, herb, etc) |
| 28 | 0x46 | 71 | Jump over fence |
| 29 | 0x4A | 75 | Jump up ledge? |
| 30 | 0x4B | 72 | Jump down ledge |
| 31 | 0x4C | 100 | Jump up ledge? |
| 32 | 0x4D | 104 | Jump down ledge? |
| 33 | 0x4E | 46 | Land from jump down ledge? |
| 34 | 0x4F | 126 | Jump across pit |
| 35 | 0x50 | 29 | Land from jumping across pit |
| 36 | 0x51 | 100 | Jump up ledge? |
| 37 | 0x52 | 154 | Jump up ledge? |
| 38 | 0x53 | 126 | Jump across pit? |
| 39 | 0x64 | 60 | Midair loop? |
| 40 | 0x65 | 60 | Midair loop? |
| 41 | 0x67 | 60 | Midair loop? |
| 42 | 0x68 | 60 | Midair loop? |
| 43 | 0x69 | 100 | Step down from something? |
| 44 | 0x6E | 121 | Falling down and holding onto ledge |
| 45 | 0x70 | 388 | Holding onto ledge loop? |
| 46 | 0x71 | 196 | Someone helping to climb up from ledge |
| 47 | 0x72 | 251 | Helping a player climb up from ledge |
| 48 | 0x73 | 261 | Falling down from ledge a great length |
| 49 | 0x74 | 306 | Climbing up from ledge |
| 50 | 0x78 | 134 | Standing next to coop door |
| 51 | 0x79 | 338 | Standing next to coop door loop |
| 52 | 0x7D | 180 | Standing still (as in 1-1?) |
| 53 | 0x7E | 550 | No animation? (long freeze) |
| 54 | 0x7F | 1 | No animation? |
| 55 | 0x82 | 36 | "Come on!" voice command animation |
| 56 | 0x83 | 40 | "Go!" voice command animation |
| 57 | 0x84 | 59 | "Thanks." voice command animation |
| 58 | 0x85 | 77 | "No." voice command animation? (unused?) |
| 59 | 0x86 | 54 | "You do this." or "You take this." voice command animation? |
| 60 | 0x87 | 45 | "Wait!" voice command animation |
| 61 | 0x99 | 20 | Quick turn to left? (very very fast) |
| 62 | 0x9A | 20 | Quick turn to right? (very very fast) |
| 63 | 0x9B | 20 | Quick turn to left? (very very fast) |
| 64 | 0x9C | 20 | Quick turn to right? (very very fast) |
| 65 | 0x9D | 20 | Quick motion right? |
| 66 | 0x9E | 20 | Quick motion left? |
| 67 | 0xA0 | 32 | Quick duck (into cover?) |
| 68 | 0xA1 | 100 | Ducking (in cover?) |
| 69 | 0xA2 | 33 | Standing up from duck (from cover?) |
| 70 | 0xA3 | 70 | Rotating left from right while ducking |
| 71 | 0xA4 | 70 | Rotating right from left while ducking |
| 72 | 0xA5 | 40 | Weird motion while ducking |
| 73 | 0xA6 | 46 | Weird motion while ducking |
| 74 | 0xA7 | 48 | Weird motion while ducking |
| 75 | 0xA8 | 90 | Healing while in cover? |
| 76 | 0xAA | 60 | Picking up or giving item while in cover |
| 77 | 0xAB | 120 | Weird motion while ducking |
| 78 | 0xAC | 180 | Weird motion while ducking |
| 79 | 0xAD | 44 | "Come here" hand motion while ducking |
| 80 | 0xAE | 54 | "Go" hand motion while ducking |
| 81 | 0xB0 | 41 | "Wait" hand motion while ducking |
| 82 | 0xB4 | 175 | Starting idle animation |
| 83 | 0xB5 | 180 | Standing idle? |
| 84 | 0xB6 | 320 | Idle animation (looking left and right) |
| 85 | 0xB7 | 130 | Idle animation (touching chin) |
| 86 | 0xBA | 181 | Idle animation (touching ponytail) |
| 87 | 0xBB | 200 | Idle animation (left arm on hips) |
| 88 | 0xBC | 140 | Taunt (whistle) |
| 89 | 0xBE | 55 | Discard item |
| 90 | 0xC8 | 70 | Drop down flamethrower? |
| 91 | 0xC9 | 80 | Pick up down flamethrower? |
| 92 | 0xCA | 68 | Put flamethrower on wall? |
| 93 | 0xCB | 80 | Taking flamethrower from wall? |
| 94 | 0xCC | 70 | Dropping down 6-3 rocket launcher |
| 95 | 0xCD | 80 | Picking up 6-3 rocket launcher from ground |
| 96 | 0xCE | 80 | Picking up 6-3 rocket launcher from table |
| 97 | 0xCF | 80 | Giving item to player? |
| 98 | 0xD0 | 60 | Picking up or dropping item to ground? |
| 99 | 0xD1 | 120 | Eating egg |
| 100 | 0xD2 | 180 | After eating rotten egg |
| 101 | 0xD3 | 60 | Quick pick up or drop down |
| 102 | 0xD4 | 30 | Super quick version of 101 |
| 103 | 0xD5 | 20 | Quick pick up item in front of player? |
| 104 | 0xE0 | 170 | Loading 6-3 rocket launcher for other player |
| 105 | 0xE6 | 171 | Resutating partner |
| 106 | 0xE7 | 171 | Being resutated |
| 107 | 0xE8 | 171 | Also resutating partner |
| 108 | 0xE9 | 171 | Also being resutated |

## em84atk: em84atk.lmt (2nd Jill boss fight)

`pawn\em\em84\motion\em84atk` in uEm84.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 81 | Preparing to fire forward from ducking position |
| 2 | 0x01 | 51 | Holstering guns and ducking |
| 3 | 0x02 | 51 | Aiming right |
| 4 | 0x03 | 81 | Roll left into an aiming stance |
| 5 | 0x04 | 81 | Roll right into an aiming stance |
| 6 | 0x05 | 101 | Roll forward and then aim left |
| 7 | 0x06 | 112 | Turn right, backflip and then aim forward |
| 8 | 0x0A | 91 | Stand up from ducking and aim left and right |
| 9 | 0x0B | 71 | Quicker variant of 8 |
| 10 | 0x0C | 280 | Aiming left and right with both guns |
| 11 | 0x0D | 241 | Firing left and right, slowly moving the aim forward |
| 12 | 0x0E | 631 | Firing left and right, slowly rotating |
| 13 | 0x0F | 77 | Holstering guns and ducking |
| 14 | 0x1E | 280 | Aiming 45 degrees upwards |
| 15 | 0x1F | 280 | Same as 14? |
| 16 | 0x20 | 280 | Aiming 45 degrees downwards |
| 17 | 0x21 | 61 | Firing 45 degrees upwards |
| 18 | 0x22 | 61 | Current animation shaking (supposed to mimic firing?) |
| 19 | 0x23 | 61 | Firing forward |
| 20 | 0x24 | 61 | Current animation shaking |
| 21 | 0x25 | 61 | Firing 45 degrees downwards |
| 22 | 0x26 | 61 | Current animation shaking |
| 23 | 0x33 | 122 | Kicking similar to a butterfly kick (starting and ending in a duck position) |
| 24 | 0x34 | 91 | Very low sweep kick (ending in a duck position) |
| 25 | 0x35 | 156 | Sliding forward while firing |
| 26 | 0x36 | 41 | Dashing/dodging forward |
| 27 | 0x3C | 160 | Grabbing enemy and throwing them back |
| 28 | 0x3D | 160 | Variant or same as 27? |
| 29 | 0x3E | 169 | Very long jump forward |

## em84act: em84act.lmt (2nd Jill boss fight)

`pawn\em\em84\motion\em84act` in uEm84.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 41 | Climbing wall? |
| 2 | 0x01 | 25 | Climbing wall? |
| 3 | 0x02 | 81 | Long backflip |
| 4 | 0x03 | 65 | Landing from a jump |
| 5 | 0x04 | 91 | Swinging right while holding onto a wall or pole |
| 6 | 0x05 | 81 | Same as 5, but ending with holding onto a wall |
| 7 | 0x06 | 36 | Changing duck stance |
| 8 | 0x07 | 81 | Turning 180 degrees and doing a long flip |
| 9 | 0x14 | 20 | Starting to jump from a duck? |
| 10 | 0x15 | 70 | Flip far to the left |
| 11 | 0x16 | 71 | Roll to the left |
| 12 | 0x17 | 71 | Roll to the right |
| 13 | 0x1E | 56 | Running up wall or ceiling? |
| 14 | 0x1F | 72 | Flippig backwards from animation 13 |
| 15 | 0x20 | 280 | Looping pose at end of animation 13 |
| 16 | 0x21 | 280 | Same as 15? |
| 17 | 0x22 | 61 | Shaking in same pose as 14 (firing?) |
| 18 | 0x23 | 61 | Same as 17? |
| 19 | 0x28 | 223 | "Come here" hand motion and then back flip backwards (intro animation when em84 spawns) |
| 20 | 0x32 | 132 | Jumping up to a ledge, and then sitting and doing a pose |
| 21 | 0x33 | 85 | Jumping forward after animation 20 |
| 22 | 0x34 | 140 | Loop of pose in animation 20 |
| 23 | 0x35 | 121 | "Come here" hand motion in same pose as 22 |
| 24 | 0x64 | 104 | Struggling to get loose while player is grabbing Jill |
| 25 | 0x65 | 71 | Similar as 24 |
| 26 | 0x66 | 145 | Succesfully getting loose and kicking and punching player |
| 27 | 0x67 | 145 | Similar to 26 but doing a headbutt instead of a kick |
| 28 | 0x68 | 87 | Slowly ducking |
| 29 | 0x69 | 127 | Slowly turning and then ducking |
| 30 | 0x6E | 41 | Device being grabbed? |
| 31 | 0x6F | 100 | Longer variant of 30 |
| 32 | 0x70 | 91 | Kicking forward while in animation 24 |
| 33 | 0x71 | 421 | Device removed while in animation 24 |
| 34 | 0x78 | 75 | Jill on the ground |
| 35 | 0x79 | 90 | Device being grabbed while Jill is on ground |
| 36 | 0x7A | 186 | Getting back up after being on the ground and doing a kick |
| 37 | 0x7B | 596 | Device removed while in animation 35 |

## em83dmg: em83 dmg (Jill battlesuit zip up)

`pawn\em\em83\motion\em83dmg` in uEm83.arc. Theumer115, 2013-10-05.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 78 | Hit Front |
| 2 | 0x01 | 85 | Hit Back |
| 3 | 0x02 | 70 | Shot Front |
| 4 | 0x03 | 60 | Shot Back |
| 5 | 0x04 | 76 | Fall to Back |
| 6 | 0x05 | 79 | Fall to Front |
| 7 | 0x06 | 75 | Stand Up (Fall to Back) |
| 8 | 0x07 | 94 | Stand Up (Fall to Front) |
| 9 | 0x08 | 466 | Dying |
| 10 | 0x09 | 110 | Fall to Back (After Majini Grab) |
| 11 | 0x0A | 96 | Hit Left |
| 12 | 0x0C | 85 | Hit by pole |
| 13 | 0x0D | 85 | Hit by pole |
| 14 | 0x0F | 116 | Fall to Back (Short Distance) |
| 15 | 0x10 | 74 | Cover Explosion |
| 16 | 0x11 | 140 | Burning |
| 17 | 0x14 | 160 | Hit from Back |
| 18 | 0x15 | 165 | Electricy |
| 19 | 0x16 | 45 | Lay (Fall to Back) |
| 20 | 0x17 | 59 | Lay (Fall to Front) |
| 21 | 0x18 | 57 | Blinded |
| 22 | 0x19 | 379 | Burning to Death |
| 23 | 0x1E | 802 | Slowly Stand Up (Face Up) |
| 24 | 0x1F | 802 | Slowly Stand up (Face down) |
| 25 | 0x23 | 146 | Thrown Forward |
| 26 | 0x24 | 278 | Hit by Skull Crusher Animation |
| 27 | 0x25 | 180 | Laying on Back |
| 28 | 0x26 | 180 | Laying (Face down) |

## em20: em20.lmt (Executioner)

`pawn\em\em20\motion\em20` in uEm20.arc. wilsonso, 2011-01-29.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 491 | Holding Axe |
| 2 | 0x01 | 170 | Turn Back |
| 3 | 0x02 | 54 | Start To Walk |
| 4 | 0x03 | 60 | Walking Forward (Fast) |
| 5 | 0x04 | 94 | Walking Forward (Slow) |
| 6 | 0x06 | 94 | Turn Left |
| 7 | 0x08 | 94 | Turn Right |
| 8 | 0x0A | 78 | Raise Axe? |
| 9 | 0x0B | 78 | Raise Axe? |
| 10 | 0x0D | 154 | Climb Up |
| 11 | 0x0E | 156 | Jump? |
| 12 | 0x0F | 60 | Land |
| 13 | 0x10 | 98 | Jump? |
| 14 | 0x11 | 116 | Jump? |
| 15 | 0x12 | 120 | Jump? |
| 16 | 0x16 | 99 | Walk Backward |
| 17 | 0x17 | 90 | Same as 16? |
| 18 | 0x1D | 78 | Same as 16? |
| 19 | 0x1E | 78 | Same as 16? |
| 20 | 0x20 | 51 | Raise Axe? |
| 21 | 0x21 | 385 | Axe Attack Combo (Left, Right, Down, Right) |
| 22 | 0x22 | 65 | Put Down Axe? |
| 23 | 0x23 | 336 | Axe Attack (Down) |
| 24 | 0x24 | 286 | Axe Attack (Back) |
| 25 | 0x25 | 120 | Point Forward |
| 26 | 0x26 | 320 | Axe Attack (Circular) |
| 27 | 0x27 | 159 | Axe Attack Combo (Left, Right) |
| 28 | 0x28 | 336 | Same as 23? |
| 29 | 0x29 | 336 | Same as 23? |
| 30 | 0x2A | 150 | Start Grab |
| 31 | 0x2B | 421 | Grab And Raise Up |
| 32 | 0x2C | 401 | Hit the ground vertically? |
| 33 | 0x2D | 401 | Same as 32? |
| 34 | 0x2E | 401 | Same as 32? |
| 35 | 0x30 | 229 | Fall Down |
| 36 | 0x31 | 300 | Crouch (too much damage) |
| 37 | 0x32 | 340 | Fall Back (hit from front) |
| 38 | 0x33 | 60 | Move Forward (hit from back) |
| 39 | 0x34 | 200 | Turn Back (hit from front) |
| 40 | 0x64 | 481 | Being Grabbed (motion for player) |
| 41 | 0x65 | 481 | Same as 40? |
| 42 | 0x66 | 45 | Land? |
| 43 | 0x8E | 299 | Swell |

## pl00wp22: Stun Rod (pl00wp22.lmt)

`pawn\pl\pl00\motion\pl00wp22` in uWp22.arc. wilsonso, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 180 | Stand Still |
| 2 | 0x01 | 60 | Walking |
| 3 | 0x02 | 60 | Walking (look at left) |
| 4 | 0x03 | 60 | Walking (look at right) |
| 5 | 0x04 | 45 | Running |
| 6 | 0x05 | 45 | Running (look at left) |
| 7 | 0x06 | 45 | Running (look at right) |
| 8 | 0x07 | 46 | Walk Back |
| 9 | 0x08 | 46 | 180 Turn (Clockwise) |
| 10 | 0x09 | 82 | Turn Left |
| 11 | 0x0A | 82 | Turn Right |
| 12 | 0x0B | 32 | Stop? |
| 13 | 0x0C | 52 | Move Left |
| 14 | 0x0D | 52 | Move Right |
| 15 | 0x14 | 46 | Take Weapon |
| 16 | 0x15 | 32 | Start Aiming (Up) |
| 17 | 0x16 | 32 | Start Aiming (Front) |
| 18 | 0x17 | 32 | Start Aiming (Down) |
| 19 | 0x18 | 32 | After Aiming? |
| 20 | 0x19 | 80 | Aiming (Up) |
| 21 | 0x1A | 80 | Aiming (Front) |
| 22 | 0x1B | 80 | Aiming (Down) |
| 23 | 0x1C | 81 | Attack (Up) |
| 24 | 0x1D | 81 | Attack (Front) |
| 25 | 0x1E | 81 | Attack (Down) |
| 26 | 0x22 | 20 | After Aiming (Up) |
| 27 | 0x23 | 20 | After Aiming (Front) |
| 28 | 0x24 | 20 | After Aiming (Down) |
| 29 | 0x28 | 17 | Take Knife? |
| 30 | 0x29 | 40 | Take Knife (Up) |
| 31 | 0x2A | 40 | Take Knife (Front) |
| 32 | 0x2B | 40 | Take Knife (Down) |
| 33 | 0x2F | 18 | Put Back Knife (Up) |
| 34 | 0x30 | 19 | Put Back Knife (Front) |
| 35 | 0x31 | 18 | Put Back Knife (Down) |
| 36 | 0x32 | 50 | Knife Attack (Up) |
| 37 | 0x33 | 50 | Knife Attack (Front) |
| 38 | 0x34 | 50 | Knife Attack (Down) |
| 39 | 0x3C | 80 | Aiming (Leg Part) (Up) |
| 40 | 0x3D | 80 | Aiming (Leg Part) (Front) |
| 41 | 0x3E | 80 | Aiming (Leg Part) (Down) |
| 42 | 0x3F | 81 | Attack (Leg Part (Up) |
| 43 | 0x40 | 81 | Attack (Leg Part (Front) |
| 44 | 0x41 | 81 | Attack (Leg Part (Down) |
| 45 | 0x42 | 41 | Turn Left (Leg Part) |
| 46 | 0x43 | 41 | Turn Right (Leg Part) |
| 47 | 0x44 | 41 | Same as 45? |
| 48 | 0x45 | 41 | Same as 46? |
| 49 | 0x46 | 41 | Same as 45? |
| 50 | 0x47 | 41 | Same as 46? |
| 51 | 0x6E | 1 | No Motion? |
| 52 | 0x73 | 1 | No Motion? |

## pl00wp02: pl00wp02 (male handgun; every gun/magnum list has 49)

`pawn\pl\pl00\motion\pl00wp02` in s202.arc. Ikeven, 2011-01-31.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 180 | Standing holding handgun |
| 2 | 0x01 | 60 | Walk hold handgun |
| 3 | 0x02 | 60 | Walk hold handgun looki left |
| 4 | 0x03 | 60 | walk hold looking right |
| 5 | 0x04 | 45 | Run with handgun |
| 6 | 0x05 | 45 | Run with handgun |
| 7 | 0x06 | 45 | Run with handgun |
| 8 | 0x07 | 46 | Fallback with handgun |
| 9 | 0x08 | 46 | Quick turn with handgun |
| 10 | 0x09 | 82 | move mouse left w hg |
| 11 | 0x0A | 82 | move mouse right w hg |
| 12 | 0x0B | 32 | stop walking |
| 13 | 0x0C | 52 | Strafe left |
| 14 | 0x0D | 52 | strafe right |
| 15 | 0x14 | 35 | Pull handgun |
| 16 | 0x15 | 28 | Start Aiming up |
| 17 | 0x16 | 28 | Start Aiming  front! |
| 18 | 0x17 | 28 | Start Aiming down |
| 19 | 0x18 | 30 | Stop aiming |
| 20 | 0x19 | 80 | Aiming up |
| 21 | 0x1A | 80 | Aiming front! |
| 22 | 0x1B | 80 | Aiming down |
| 23 | 0x1C | 43 | Firing up! |
| 24 | 0x1D | 43 | Firing |
| 25 | 0x1E | 43 | Firing down |
| 26 | 0x1F | 102 | Reload while aiming up |
| 27 | 0x20 | 102 | Reload aiming front |
| 28 | 0x21 | 102 | reload aiming down |
| 29 | 0x22 | 20 | Aim/hold UP |
| 30 | 0x23 | 20 | Aim/hold front |
| 31 | 0x24 | 20 | Aim/hold down |
| 32 | 0x3C | 80 | Stand injured |
| 33 | 0x3D | 80 | An injured animation (33-49 not checked by the poster) |
| 34 | 0x3E | 80 | An injured animation (33-49 not checked by the poster) |
| 35 | 0x3F | 43 | An injured animation (33-49 not checked by the poster) |
| 36 | 0x40 | 43 | An injured animation (33-49 not checked by the poster) |
| 37 | 0x41 | 43 | An injured animation (33-49 not checked by the poster) |
| 38 | 0x42 | 41 | An injured animation (33-49 not checked by the poster) |
| 39 | 0x43 | 41 | An injured animation (33-49 not checked by the poster) |
| 40 | 0x44 | 41 | An injured animation (33-49 not checked by the poster) |
| 41 | 0x45 | 41 | An injured animation (33-49 not checked by the poster) |
| 42 | 0x46 | 41 | An injured animation (33-49 not checked by the poster) |
| 43 | 0x47 | 41 | An injured animation (33-49 not checked by the poster) |
| 44 | 0x48 | 102 | An injured animation (33-49 not checked by the poster) |
| 45 | 0x49 | 102 | An injured animation (33-49 not checked by the poster) |
| 46 | 0x4A | 102 | An injured animation (33-49 not checked by the poster) |
| 47 | 0x4B | 102 | An injured animation (33-49 not checked by the poster) |
| 48 | 0x6E | 1 | An injured animation (33-49 not checked by the poster) |
| 49 | 0x73 | 1 | An injured animation (33-49 not checked by the poster) |

## wp05: wp05.lmt (bolt action rifle, the gun itself)

`pawn\wp\wp05\motion\wp05` in uWp05.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 1 | idle (Chris) |
| 2 | 0x02 | 107 | firing (Chris) |
| 3 | 0x04 | 220 | reloading (Chris) |
| 4 | 0x14 | 1 | idle (Sheva) |
| 5 | 0x16 | 107 | firing (Sheva) |
| 6 | 0x18 | 220 | reloading (Sheva) |

## pl01wp05: pl01wp05 (female, bolt action rifle; incomplete)

`pawn\pl\pl01\motion\pl01wp05` in uWp05.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 2 | 0x01 | 56 | walk forward |
| 17 | 0x16 | 42 | start aiming forward |
| 23 | 0x1C | 107 | shoot upwards (includes the cocking action) |
| 24 | 0x1D | 107 | shoot forward (includes the cocking action) |
| 25 | 0x1E | 107 | shoot downwards (includes the cocking action) |
| 26 | 0x1F | 220 | reloading while looking up |
| 27 | 0x20 | 220 | reloading while looking forward |
| 28 | 0x21 | 220 | reloading while looking downwards |
| 40 | 0x44 | 41 | Turning right (only legs move?) |

## pl00wp0a: pl00wp0a.lmt (male, mine)

`pawn\pl\pl00\motion\pl00wp0a` in uWp0a.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x14 | 48 | equip mine |
| 2 | 0x1D | 75 | place mine |
| 3 | 0x40 | 75 | ? |
| 4 | 0x6E | 2 | ? |
| 5 | 0x73 | 2 | ? |

## pl00wp0d: pl00wp0d.lmt (male, rocket launcher; incomplete)

`pawn\pl\pl00\motion\pl00wp0d` in uWp0d.arc. Sectus, 2011-01-28.

| # | id | frames | name |
|---|---|---|---|
| 1 | 0x00 | 180 | stand still |
| 2 | 0x01 | 60 | walking forward |
| 5 | 0x04 | 45 | running forward |
| 21 | 0x1A | 80 | aiming forward |
| 24 | 0x1D | 99 | firing forward |
| 36 | 0x2F | 120 | preparing to reload rocket with partner? |
| 37 | 0x30 | 220 | loading new rocket from ground |
