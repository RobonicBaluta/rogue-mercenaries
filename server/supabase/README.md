# Rogue Mercenaries leaderboards (Supabase)

The online boards of the plan at https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN, with the user's answers of
2026-12-02: Supabase, a chosen name with an optional Steam link, the daily board first, two-player runs on boards of
their own, the unlocked package never posting, checks on arrival and moderation.

- `migrations/20261202110000_leaderboards.sql`: the tables (`versions`, `players`, `runs`, `reports`, `link_codes`), their
  row-level security (only the service role writes; anyone reads runs that are not hidden and the names and verified
  marks of players who are not blocked, never a secret or a Steam id) and the `board_entries` view the boards read.
- `functions/_shared/receipt.ts`: the checks on arrival, run on the mod's record (`rm::RunReceipt`,
  `core/include/rm/receipt.h`): a version in `versions`, not the unlocked package, no developer settings, the total equal
  to its arenas' scores, arena counts that add up, points no kill could give or kills faster than possible refused, a
  daily only on its own UTC day (an hour's grace after midnight).
- `functions/register`: a player joins or renames (`POST {id, secret, name}`): the mod makes the ID and a 64-hex secret
  on the player's PC; the table keeps the secret's SHA-256.
- `functions/submit`: a record arrives (`POST {id, secret, receipt}`); one daily a player a day, the first to arrive.
- `tests/receipt.test.ts`: `node --test server/supabase/tests/receipt.test.ts` (Node 22.6 or newer runs TypeScript).

## Going up

Through the Supabase MCP server in the project's `.mcp.json` (the user signs in with `/mcp`): apply the migration, deploy
the two functions, then add the version that may post (`insert into public.versions (version) values ('<version>')`).
Check the pinned `@supabase/supabase-js` version and the functions' defaults against the Supabase docs at that time.

Up since 2026-12-02 on the user's project (ref `thnvcpqrmradrzxktisc`, https://thnvcpqrmradrzxktisc.supabase.co): the
migration `leaderboards`, the functions `register` and `submit` (verify_jwt off: they check the player's secret
themselves), called with the project's publishable key in the `apikey` header. `versions` stays empty until the release
that sends runs. The functions read the new secret key (`SUPABASE_SECRET_KEYS`) Supabase puts in their environment.

Checked that day with the publishable key: register 201 and a wrong secret 403; submit 422 while the version is not
listed, 201 once listed, 409 for the same run and for a second daily the same day, 422 for a total that is not its
arenas'; `board_entries` shows the run; the public key cannot read `secret_hash` or `versions`, insert into `runs` or
change `players` (401 each).

The security advisor's warnings about `public.rls_auto_enable()` are Supabase's own helper (an event trigger that turns
row-level security on for new tables), not this migration's.

## The game's side (0.3.4b)

`migrations/20261202120000_board_page.sql`: `board_page(p_board, p_day, p_length, p_players, p_endless, p_by_arenas,
p_player, p_limit)`, called as `POST /rest/v1/rpc/board_page`: each player's best entry on a board, ranked (by total, or
by arenas cleared first; ties to more arenas, then the shorter time), the first `p_limit` places and the asking player's
own row, with how many players the board has. Applied 2026-12-02 and checked: through the publishable key, and with
three players inside a rolled-back transaction (the best of each counted once, the shorter time ahead on a tie, the own
row past the top, endless by arenas).

The mod (`core/runs/leaderboard.cpp`, `adapters/re5/src/leaderboard_net.cpp`, `board_menus.h`) registers once it has a
run to send, sends the outbox's records one at a time from the menus, drops a record the service took, has already or
refused for good, keeps them all when its version is not listed (`this mod version does not post`), and asks
`board_page` for the LEADERBOARDS tabs. **Each release that sends adds its version**:
`insert into public.versions (version) values ('<version>')`.

## The refined boards (0.3.4h, 2026-12-03)

`migrations/20261203090000_board_view.sql`: `board_view(p_board, p_period, p_day, p_length, p_players, p_endless,
p_by_arenas, p_character, p_player, p_limit, p_around)`, called as `POST /rest/v1/rpc/board_view`: board_page with a
period (`today`: a daily's own day, else the UTC day it was posted; `week`: `runs.week`; `all`), one character's runs,
the places `p_around` either side of the asking player's own, and each row's run (`run`, `run_id`, `hits` summed from the
record's arenas, `perks`, `version`, `created_at`, `arenas`), so the game previews and opens a run without another call.
The same migration adds `reports.reporter` (one report a player a run).

`functions/report`: a player reports a run from the game's run card (`POST {id, secret, run, reason}`): only a player the
boards know, never their own run; 201, 409 when reported already, 404 to join first, 410 when the run is gone.

Applied and deployed 2026-12-03 and checked with the publishable key (the periods, the character filter, the rows
around a player; the report function's 400 and 404).

## Ascension (2026-12-08)

A run's record carries its Ascension level (`ascension`, 0 to 30; a record without one is level 0), on the `runs` board
only: `functions/_shared/receipt.ts` refuses another value, or a level on the daily or style board.
`migrations/20261208100000_ascension.sql` adds two generated columns to `runs`, both read from the stored record:
`ascension` and `ranked`, the score raised 10% a level (`round(total * (1 + 0.1 * ascension))`, the user's pick "Score,
raised by the level"). It also adds them to the end of `board_entries`, and adds
`board_view2(...)`: board_view's parameters and rows, ranked by `ranked`, each row with its `ascension` and `ranked`.
board_view stays as it was for the versions before; the mod calls board_view2 from the Ascension build on. The
submit function inserts as before.

Tried inside a rolled-back transaction first: board_view2 has the same top 10 as board_view while every run is level 0,
and a record changed to level 7 ranked 51,614 as 87,744. Then applied and submit redeployed (version 3) on 2026-12-08.
Checked with the publishable key: board_view2 answers, and submit answers `{}` with 400.

## Long Endless runs (2026-12-15)

Discord "my record in the clouds" (1582476028196950277): an Endless run of 80 arenas was answered `422 bad arenas`
(`LIMITS.arenas` was 60), the game dropped the record as refused, and so it paid no BOUNTY. `_shared/receipt.ts` now takes
500 arenas and 200 perks (it was 12, and a run keeps every perk and curse), and `submit` logs each refusal (`submit: refused
<why> <player> {run, version, board, arenas, perks, total}`). The size that bounds the arenas: board_view2's rows carry
their runs' arenas, 134 bytes each on the live table, and the game stops reading an answer at 256 KB up to 0.3.9b (about
1,900 arenas over a board's rows), at 2 MB after it.

Up since 2026-12-15 20:44 UTC: `submit` alone (version 9, verify_jwt off), `receipt.ts` and `submit/index.ts` from 2f5545f,
the other five files still 7e8402e's, as they were live (main's `season.ts`, `achievements.ts` and their data go with the
wardrobe rollout, which has its own migrations first). Read back and compared: the same files byte for byte, but for the empty
line at the end of `season.ts`, which the live one lacks. Checked with the publishable key: GET 405, `{}` 400, an unknown
player 404. The wardrobe rollout deploys `submit` from main, which has this too.

## Fair play: held runs and the review list (2026-12-17)

The Cheaters workshop (https://claude.ai/artifact/71TMiAFKCJnzc1Qq5P4mer, desk `cheaters`; leaderboards-moderation folded in).

- `migrations/20261217120000_review.sql`: `runs.review` (`held`, `approved`, `hidden`), `review_why`, `reviewed_at`;
  `reports.closed_at` and `outcome` (`fine`, `hidden`, `blocked`). Applied live as `review` (20261217115613).
- `functions/_shared/receipt.ts`: the record's new fields (`redos`, `save_mismatch`, `rules_changed`, `marks`, an arena's
  `redo`), all optional so older records still pass. Refused: changed rule files, an older save put back. `reviewReason`
  holds a run over the ceilings (`CEILINGS`: a boss clear over 14,125 points, over 3,000 points a kill in an arena of 20 kills
  or more) or with the game's trainer marks, in the player's words.
- `functions/submit`: a held run goes in hidden, `review: 'held'`, unpaid; the 201 says `held: true` and why.
- `functions/_shared/review.ts` through `functions/season-desk` (`x-desk-key`): `review_list` (held runs, open reports, the
  fortnight's decisions), `review_approve` (back on the boards; a BOUNTY row a hide took back returns to its `was`, a run never
  paid is paid as on the day it was played; no pay for a blocked player), `review_hide` (its BOUNTY rows to `refused`, `was`
  keeping what they were, the note `taken back <day>: <why>`), `review_block` / `review_unblock`, `report_close`,
  `review_recheck` (the season's runs on the boards that a check now holds go held; their BOUNTY stays until a hide).
- `functions/notices` (verify_jwt off): `POST {id, secret}` answers the Steam account's runs held, hidden or approved in the
  last 60 days, newest first; the game shows them as cards.
- `tests/review.test.ts`: the ceilings, the marks, the new fields, every desk action against the fake database.
- Live since 2026-12-17: `submit` v11 (receipt, review), `season-desk` v5 (review), `notices` v1. Each was deployed with
  the live copies of `http.ts`, `season.ts`, `season_data.ts`, `achievements.ts` and `achievements_data.ts` (the live state at
  43d28898; the wardrobe rollout is not live yet), and read back against these files. One slip in submit v11's copy of
  `season.ts`: `discordClaim` reads `tierOf(...).id` where the file has `tierOf(...)?.id`. submit never calls it; the next
  submit deploy puts it right. The same day: JackRoanoke's runs from run_0084 on (54) and MERCENARY_15A1's run_0106 and
  run_0107 hidden, their BOUNTY rows refused with `was = 'paid'` (11,767,860 and 2,016,948); the three reports on God_Wesker
  closed as fine; `review_recheck` over season 1 (2,208 runs) held one run, God_Wesker's run_0274 (arena 18, 3,029 points a
  kill).
- Live since 2026-12-20 10:17 UTC (desk `the-season-desk-function-has-no-fine-yet`, staged in build/deploy/season-desk-fine):
  migration `review_fine` (20261219120000, live as 20261220095930: `runs_review_check` takes `fine`) and `season-desk` v7,
  verify_jwt off: main's
  `season-desk/index.ts`, `review.ts`, `receipt.ts`, `notices.ts` and `lobbies.ts` with 7e8402e's `http.ts`, `season.ts`,
  `season_data.ts`, `achievements.ts` and `achievements_data.ts` (the wardrobe rollout is still not live); read back, all ten
  files as these after CRLF to LF. It replaced a v6 not written down here (07cf728c's index, review, receipt and notices with
  7e8402e's season files, updated 2026-12-18 18:47 UTC, the same moment as `submit` v12 and `notices` v2). Probed with the desk
  key: `runs_page {limit: 1}` answers a row with its record, `review_fine` and `review_hold` without an id 400 "bad run id",
  `review_list` as before; `lobbies` answers 500 until migration `20261219230000_lobbies` is applied. Deploying by hand: the
  call's text turns a written `\u2028` into the character itself (the first try's bundle failed on `lobbies.ts`' regex), so
  `lobbies.ts`' `\u2028\u2029` went in typed as `\u005cu2028\u005cu2029`; the control-character escapes pass as they are.

## Rolled out: the wardrobe on the boards, the Interactive Leaderboard, public lobbies (2026-12-20)

The four parts of main that waited on the server went up together in one terminal `claude` session on desktop-ejb6m8p (after
the user's `/mcp` sign-in), in the order this section used to list; no Supabase confirm prompt on any step. Desk `-p` chats
still can't do such a rollout (they cancel the confirm the catalogue's `delete from public.season_tiers` and a `drop
constraint` ask for, and some have no sign-in); don't reword SQL to dodge the check.

- **The WARDROBE on the boards** (desk `wardrobe`, `background-in-leaderboards`; the user, 2026-12-18: "leaderboards
  backgrounds don't show for other users, just yourself, all cosmetics should show as they are for everyone else too"): the
  catalogue's 13 hidden achievement items, `looks.pc`, `season` `wear_pc`, `season_looks` showing the PC's looks over the
  season's.
- **The Interactive Leaderboard** (desk `interactive-leaderboard`): `review_fine`, `review_hold`, `runs_page` (in
  `season-desk` since v7, "Fair play" above), and now the NIGHTMARE boss ceiling on arrival (`submit` from main).
- **Public lobbies** (desk `online-2`, F1 "post"): the `lobbies` table, the `lobbies` function, `season-desk`'s `lobbies`.
  The bot's VM deploy is separate and still the user's (`npm run deploy`).
- **0.3.9h on the boards**: `0.3.9h` in `versions` with `bounty` true (done earlier the same day).

What was done, each step checked:

0. Tests: `node --test server/supabase/tests/*.ts` 123 of 123; `season_sql.mjs` on PGlite 15 of 15, after one fix to the
   test itself: `season_start`'s case started season 1 on 2026-12-20 and expected `season_current()` empty ("starts on the
   20th"), which stopped holding on the 20th; it now expects the season running from that day to its end.
1. Before: migrations up to `review_fine`; `season` v4 (7e8402e's files), `submit` v12, `season-desk` v7, `notices` v2.
   `submit` v12 (2026-12-18 18:47 UTC, not written down before) read back: 07cf728c's `submit/index.ts` and `receipt.ts`
   with 7e8402e's season files and the old `tierOf(...).id` slip, nothing newer than the repo. Ledger up to id 3,153: 85
   wallet/status sums (paid 192,141,495, refused 13,784,808), kept as an md5; owned 56 (19 by achievement); catalogue 47,
   equal column for column to the file's first 47 rows (md5); tiers bronze to diamond; season 1 a test season from
   2026-12-10 15:39 UTC.
2. `0.3.9h` in `versions` (earlier).
3. `season_catalogue_achievement_looks` = `migrations/20261211100100_season_catalogue.sql` as it is, live as
   20261220111919: catalogue 60, all 60 equal to the file (md5), the same tiers, season 1's start and test mark unchanged.
4. `wardrobe_boards` = `migrations/20261214120000_wardrobe_boards.sql`, live as 20261220112029: `looks.pc`;
   `season_pc_shown`, `season_looks` and `season_link`'s bodies equal to the file's (md5), their grants as it sets them.
5. `review_fine` (earlier, live as 20261220095930).
6. `lobbies` = `migrations/20261219230000_lobbies.sql`, live as 20261220112049: 16 columns, 12 checks, its two indexes,
   row-level security with no policies, nothing for `anon`.
7. Deploys from main, verify_jwt off, entrypoint `<slug>/index.ts`, each file as its path under `functions/`:
   - `lobbies` v1 (11:23 UTC): `lobbies/index.ts`, `_shared/http.ts`, `_shared/lobbies.ts`;
   - `season` v5 (11:30 UTC): `season/index.ts` and `_shared/` `http.ts`, `season.ts`, `season_data.ts`, `achievements.ts`,
     `achievements_data.ts`, `receipt.ts`;
   - `submit` v14 (11:37 UTC): `submit/index.ts` and the same six (v13, six minutes before, lacked `season.ts`' last empty
     line; it fixes submit v11's `tierOf(...).id` slip);
   - `season-desk` v9 (11:41 UTC): `season-desk/index.ts`, those six, `_shared/review.ts`, `notices.ts`, `lobbies.ts` (v8,
     three minutes before, lacked the same empty line).
   `kofi`, `steam-link`, `notices` (v2) and the rest unchanged. `lobbies.ts`' `\u2028\u2029` went in typed as
   `\u005cu2028\u005cu2029` (a tool call's text decodes a written `\u2028`; the control-character escapes pass as they are).
8. Read back: every file of the four functions equal to main's after CRLF to LF, no file more or less. After: the same 85
   ledger sums (the same md5, no row past 3,153 yet), owned the same 56 rows (md5), catalogue 60, `looks` has `pc` (none
   worn yet: a game sends its looks with its next state ask).
9. Smoke, with the publishable key: `season` GET 405 and `{}` 400; `lobbies` `{"action":"count"}` 200 (`hosts` 0); `submit`
   `{}` 400. With the desk key: `season-desk` `runs_page {limit: 1}` 200 (a row with its record), `review_fine {}` 400
   "bad run id", `lobbies` 200 (`rows` empty), `review_list` 200.
10. Reported on the desk cards `background-in-leaderboards`, `interactive-leaderboard` and `online-2`, and in TASKS.

Afterwards a normal package wearing an achievement look logs `season: the boards show your achievement looks: ...` once and
`select wallet, pc from looks where pc <> '{}'` lists it; other PCs' boards show it within two minutes (83a807b9). A player
whose achievements give LADDER looks gets them in `owned` (`via = 'achievement'`) at their next state ask.

## Online runs on the CO-OP board (2026-12-21)

The "Online: the same run as solo" workshop's L, L1 "pair" (desk `online-runs-on-the-boards-with-bounty`): each PC posts its
own record of an online run under the run's id (`online_<epoch>`, the host's first arena's), with `"pair": {"host", "partner"}`
(its side, its partner's player id or ""). `receipt.ts` refuses a bad pair, or one on a record that is not online for two.

- `migrations/20261221120000_online_pairs.sql` (live as `online_pairs`): the runs' generated columns `pair_host`,
  `pair_partner`, `paired` (from the stored record; the submit function inserts as before) and `board_view3`: board_view2
  with an online pair's two records as one row, the host's record with the guest's player beside it (`partner`,
  `partner_name`, `partner_verified`, `partner_character`, `partner_skin`). A pair shows once both records are there and on
  the boards (neither hidden, held or blocked) and each names the other where it names one; a record with "pair" never shows
  alone. Each duo's best run counts once whoever hosted. board_view2 stays for the versions before. Checked live after: with
  no online run yet, board_view3's CO-OP board (20 rows) and a week's SHORT board (7) equal board_view2's row for row.
- `submit` v16: `review.ts` `holdPair`: a record held on arrival holds its partner's (its BOUNTY taken back until an
  approve), and one whose partner's record is held or hidden for a look arrives held. Each record is approved on its own.
  v15 read back equal to c811343a's files before the deploy; v16 read back equal to the files deployed.
- Tests: `node --test server/supabase/tests/*.ts` 125 of 125; on PGlite `season_sql.mjs` 15 of 15 and the new
  `board_pairs_sql.mjs` 3 of 3 (it found `paired` NULL for a record without "pair" before the `coalesce`).

## The boards by points, one place a person (2026-12-21)

The user: "the leaderboards should be 1 by points ... we end up with 3rd having 1M and 4th having 4M. 2, it should show best run
so someone can't flood the leaderboards", "to show, of course we keep them all". ENDLESS and CO-OP ranked by arenas cleared
first (Tordik's 1,674,267 over 52 arenas above Russosky's 4,601,518 over 42), and five people had a place for each of their
player ids: a reinstall makes a new one (each new id had joined after the old one's last run).

- `migrations/20261221150000_boards_by_points.sql`: `board_view`, `board_view2` and `board_view3` rank by the points they show
  (`p_by_arenas` stays a parameter, for the games that send it, and does nothing) and give a person one place, their best run's.
  `private.board_people()` says who is one person: the same Steam account, else the same name in any case when its ids were
  used one after the other (each joined after the last run of the ones before it, held and hidden runs counted). A name whose
  ids played over the same time, or that two Steam accounts have, joins nobody, and neither does the game's own
  `MERCENARY_XXXX`: anyone can take any name, so a stranger with a playing player's name never takes their place (the second
  read's finding; by the name alone they did). Two ids on one PC and one Deck, both played, are one place once both are linked
  to Steam. It answers with one of the person's own ids, never the Steam id. Which ids share a Steam account is not for the
  public key to list: the `private` schema is not served by the API, and `public.board_people(p_players)` is the service
  key's only (runs_page's `person`, for the desk). A board asked with an id as `p_player` still finds that person's row.
- An online pair's row shows when it is the best run of either of the two, so a host can stand on CO-OP more than once, each
  time as a different partner's best. Rows of the asker's under another of their ids carry the asker's id, so every version
  finds "YOU". No run is hidden or removed. `board_page` (0.3.4b to 0.3.4g, last posted with on 2026-12-02) stays as it was.
- `functions/_shared/review.ts` `runs_page`: each player's `person`, so Rogue Desk's Boards tab gives the same places.
- `functions/_shared/achievements.ts`: Dream Team (`lad-team`) goes to the CO-OP board's new first. Only `season` runs it. It
  reads the records themselves: an online one counts whether or not its partner's is there.
- The game stops sending `p_by_arenas` and says "by score"; versions before still say "by arenas cleared, then score" and can
  give the gap to the next place in arenas. The run's end, after an online run that is neither player's best, says the best
  stands (it waited for the partner's record).
- Live 2026-12-21: the migration (each function's body equal to the file), `season` v7, `season-desk` v11, both read back equal
  to 137e2f52. Checked with the public key: every board, all time and this week, in board_view, board_view2 and board_view3, in
  the order of its points with no name twice; `board_people` refused; the desk's places equal board_view3's run for run.
- Tests on PGlite: `board_rank_sql.mjs` (11), `board_pairs_sql.mjs` (3).

## Enhanced Movement's own boards (2026-12-24)

The Enhanced Movement in runs workshop (https://claude.ai/artifact/5Az4uLtpqPjQiEgTJM8z5P), the user's answers: "A board of their
own: BOARDS gets a WITH EM / WITHOUT EM filter, and each side ranks on its own", and for its follow-ups "whatever I said in the
questionnaire goes" (each board its own: the first of each is a Daily Champion, the Monday card shows both).

- `migrations/20261224100000_em_boards.sql`: `runs.em`, generated from the stored record's `enhanced_movement` (true only
  when the record says so as a boolean; every record before is WITHOUT EM), and `board_view4`: board_view3 with `p_em` (null:
  ALL, every run as before; true: WITH EM; false: WITHOUT EM), each side ranked on its own (a person's best on that side, its
  places and `entries` counted there) and each row's `em`. An online pair is WITH EM when either record says so. board_view3 and
  the ones before stay for the versions that ask them.
- `functions/_shared/achievements.ts` (run by `season`): the day's places (`lad-champ`, `lad-podium`, `lad-ten`, `ach_day_top`,
  the top 100 for `lad-regular`) from each side on its own (`ref` the day, `<day> em` for WITH EM's), and the record boards
  (`lad-class`, `lad-team`, `lad-show`, `lad-first`) too (`once`, `once em`). `sec-dev` stays on every run.
- The bot's Monday card (`lib/weekly.js`) reads board_view4 for each side: WITHOUT EM's picture, and WITH EM's beside it when
  anyone played that side.
- Tests on PGlite: `board_em_sql.mjs` (3); `achievements.test.ts` (each side's places and record boards).
- Live 2026-12-24: the migration (as `em_boards`, 20261224023739; board_view4 with p_em null equal to board_view3 on SHORT and
  CO-OP, row for row; anon and authenticated may run it), `season` v9 (137e2f52's files with this achievements.ts and main's
  receipt.ts; achievements_data.ts stays at 137e2f52, read back equal). The bot's two weekly files on the VM.

## Nightmare El Gigante's achievement, RANDOM's two (2026-12-24)

- `functions/_shared/achievements_data.ts` from configs/achievements.json (scripts/achievements_sync.py): `feat-nm-gigante` (gold,
  the game's feat `nightmare_boss:el_gigante`, desk nightmare-version-of-el-gigante, 24767871), and RANDOM's `feat-dice` (silver)
  and `feat-wheel` (gold) with their PC looks `ach-feat-dice-title` and `ach-feat-wheel-badge` (desk random-character-and-skin,
  4161c9b3). Before it the server dropped these claims (an id it does not know). No migration: PC looks are this file's alone.
- Live 2026-12-24 (the user: "deploy"): `season` v10, all seven files from main 046d48ed (v9's six others were already equal to
  them), read back equal file by file. Only `season` stores claims (state, wear_pc); `submit`, `season-desk`, `steam-link` and
  `kofi` bundle the file too but never read it for claims, so they keep their older copy until their next deploy.

## GIANT SLAYERS, Project Bingo online's achievement (2026-12-25)

- `functions/_shared/achievements_data.ts` from configs/achievements.json: `feat-giant-slayers` (the game's feat
  `giant_slayers`: both players climbed Project Bingo's El Gigante in the same online arena and the arena was cleared; desk
  project-bingo-online). No migration.
- Live 2026-12-25: `season` v11, all seven files from this change before it met main's Nemesis (v10 read back equal to 046d48ed
  first), read back equal file by file. Besides achievements_data.ts, v11 also took main's newer `receipt.ts` (5b8a3a0d's DAILY
  FOR TWO check); `season` imports only its `LIMITS`, unchanged. v11's achievements_data.ts has GIANT SLAYERS but not Nemesis'
  S.T.A.R.S. and Nightmare Nemesis (desk nemesis-as-a-boss left `season` undeployed): main's next `season` deploy carries all.

## MISSIONARIES, Los Iluminados on every map's achievement (2026-12-25)

- `functions/_shared/achievements_data.ts` from configs/achievements.json: `feat-missionaries` (silver, the game's counter
  `cult_maps`: Los Iluminados' own Project Bingo arena cleared on 5 different maps) and its PC look
  `ach-feat-missionaries-title` (desk los-iluminados-as-a-possibility-on-every). No migration.
- Live 2026-12-25: `season` v12, all seven files from 8f538a1c (main ca092a98 + this change; landed as 39f7f168), read back
  equal file by file. v11 was read back first: equal to 64ec3241 but for achievements_data.ts, which lacked Nemesis'
  `feat-nemesis` and `feat-nm-nemesis` (nothing live that the repo lacks). v12 carries S.T.A.R.S., Nightmare Nemesis, GIANT
  SLAYERS and MISSIONARIES.

## Not built yet

- The Steam sign-in that links a player (Steam's OpenID: no key needed; a one-time code in `link_codes`).
- The daily's draw checked against the day (the server would need the mod's draw, rm/daily.h).
- The web board for GitHub Pages.

## Public lobbies (2026-12-19)

Desk online-2, the Online: The Next Things workshop's F1 "post": a hosts count on ONLINE CO-OP, Quick Join that hosts when
nobody is, and the Discord post per public lobby through this server and the bot (L1). The game never talks to Discord.

- `migrations/20261219230000_lobbies.sql`: `lobbies` (one row a public Rogue lobby: the Steam lobby id, the SHA-256 of the
  host's own random token, its build value and version, open / full / playing and the arena, the run's length and Ascension,
  the host's character, whether the host let the bot post it and, only then and only if they chose it, their Steam name; and
  `client`, the caller's address as an HMAC under the project's secret key, for the cap below, gone with the row).
  Row-level security on, no policies, `anon` and `authenticated` revoked.
- `functions/lobbies` (verify_jwt off, with `_shared/http.ts` and `_shared/lobbies.ts`): the game's POST with the publishable
  key. `up` (every 60 s while a public host's lobby is open, at once on a change: its token must match the row's), `down`
  (the same token), `count` (`{hosts, joinable, playing, versions}`: open seats now, the asker's build among them). A row
  unseen 150 s is no longer live; rows unseen 10 minutes are swept by the next `up`; at most 200 live at once and 3 from one
  address (429). Lobby ids must be Steam matchmaking lobbies' (top half 0x01860000); the build value is the game's, in
  capitals. The first `up` of a lobby is made only if nobody made it first (two at once: the second token gets 403).
- `season-desk` action `lobbies` (the bot's desk key): the live lobbies their hosts let it post, no tokens.
- `node --test server/supabase/tests/lobbies.test.ts`: 10 cases against the fake database.
- Live since 2026-12-20 ("Rolled out" above): the migration, `lobbies` v1 and `season-desk` v9; the bot's VM deploy waits.

### Better join: LB POST ON DISCORD and the JOIN link (2026-12-24)

Desk better-join, the Better join workshop (https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD): the host's LB POST ON
DISCORD on its lobby's empty seat, the bot's picture card with JOIN IN STEAM, the opt-in Co-op ping role.

- `migrations/20261224230000_lobbies_join.sql`: `lobbies` gains `listed` (false: the host's FRIENDS ONLY lobby, posted only
  by LB, never counted), `host` (the host's Steam id, only with a post: the JOIN link's), `pushed_at` (LB's last press) and
  `ping_at` (that press pinged the role); `lobby_pings` (one row a host: when its last ping went) and `lobby_clicks` (one row a
  caller's address as the same HMAC as `client`: the lobby its JOIN link click went to). Both with row-level security on and
  `anon`, `authenticated` revoked. `migrations/20261224233000_lobby_pings_client.sql`: each ping keeps the caller's place too.
- `up` takes `listed`, `host` and `push`: a push without a host is refused ("bad host"); one within 120 s of the last answers
  `push: {pushed: false, again}`; otherwise `pushed_at` is set and the answer is `push: {pushed: true, ping, again: 120}`, `ping`
  true (and `ping_at` = `pushed_at`) once the row is kept, at most once per host and once per caller's place every 15 minutes,
  and never within 2 minutes of any other ping (the second read: made-up host ids pinged at will without the last two).
- A GET of `lobbies` with `?join=<lobby>` is the JOIN link: 302 to `steam://joinlobby/21690/<lobby>/<host>` while the lobby is
  posted, live and open (409 full, playing or an older game's without the host's id, 410 gone, 400 not a lobby, all as plain
  text), the click kept 10 minutes under the caller's address. `{"action": "clicked"}` answers (and uses up) the lobby clicked
  from the caller's address in the last 180 s: a game Steam started for a lobby whose id RE5's Launcher.exe dropped joins it.
- `{"action": "posted"}` with the header `x-desk-key` (a `desk_keys` row's key): the bot's list, with `listed`, `pushed_at`,
  `ping_at` and `joinable` (its JOIN link works; never the host's id); 401 without it. `season-desk`'s `lobbies` stays as it was.
- `node --test server/supabase/tests/lobbies.test.ts`: 16 cases.
- Live 2026-12-24: both migrations, `lobbies` v4 (the bot reads it with its own desk key, "Discord bot (VM rm-bot)").

### Project Bingo's tag (2026-12-25)

Desk project-bingo-online, the Project Bingo online workshop (https://claude.ai/artifact/P2KyJvVkshUvBDksrEDrPa): the host's
Project Bingo version on its #online-search card.

- `migrations/20261225170000_lobbies_bingo.sql`: `lobbies.bingo` (text, '' or V1..V99: the host's Project Bingo version when
  its run plays Bingo's parts).
- `up` takes `bingo`: kept when it reads V<1-2 digits>, anything else stored as '' (never refused: an older game sends none).
  `{"action": "posted"}` returns it; the bot draws a PROJECT BINGO V3 tag left of the version on the card and adds a field.
- `node --test server/supabase/tests/lobbies.test.ts`: 17 cases.
- Live 2026-12-25: the migration (as `lobbies_bingo`), `lobbies` v5 (read back equal file by file to this change's files), the
  bot's two lobby files on the VM (the rest of the VM's folder was already equal to the local one).

## Tester logs (2026-12-09)

The user's Online: What's Next workshop (https://claude.ai/artifact/59QZtjNUr1USYhLZEJFnJW): T2 "upload", T3 "auto", T4 "card".
The game's test builds upload each online session's logs and each crash's; Rogue Desk reads them.

- `migrations/20261209180000_tester_logs.sql`: `tester_logs` (one row an upload: the short code the tester sees, the install's
  random ID, Steam name, version, DLL, kind `session|crash|previous|button`, host or guest, partner, the Steam lobby both PCs of
  a session share, how it ended, arenas, the TESTS marks, size, the file's path), `desk_keys` (only a desk key's SHA-256) and
  the private bucket `tester-logs` (ZIPs only, 10 MB each). Row-level security on, no policies, `anon` and `authenticated`
  revoked: only the functions' secret key reads or writes.
- `functions/_shared/tester_logs.ts`: the checks on arrival (the `x-rm-meta` header: base64 of UTF-8 JSON), the code, the path.
  `node --test server/supabase/tests/*.ts` runs its tests with the receipt's.
- `functions/upload-logs`: `POST` the ZIP as the body with `apikey`, `Content-Type: application/zip`, `x-rm-meta`. 201
  `{code, id}`; 400 a bad meta or not a ZIP; 413 over 10 MB; 429 over 20 in 24 hours for that install; 500 not stored.
  Since v3 (2026-12-21) the copy kept is deflated by `functions/_shared/zip.ts`: the game's ZIP only stores its files, and
  every download of it counts in the project's egress. The row's `size` is the kept copy's. Checked live: 8,369,127 bytes sent,
  1,084,314 kept, every file's CRC-32 good (code J78B, "Egress check (Claude)": it goes with the 30-day sweep).
- `functions/tester-logs`: `GET ?since=<ISO>` with `apikey` and `x-desk-key`; 200 `{uploads: [..., url]}` (signed links valid an
  hour), 401 without a known key. Each call deletes uploads older than 30 days, files first.
- The desk key: `rm_tester_logs_key.txt` in the Discord bot's folder (../re5modbot); `desk_keys` has its SHA-256 (note
  "Rogue Desk on desktop-ejb6m8p"). Another PC's desk gets its own key: a random 64-hex file there, its hash inserted.

Up since 2026-12-09 18:50 (both functions verify_jwt off: one takes anonymous uploads with its own checks, the other checks the
desk key). Checked that day: an upload 201 with code GYCH (a marked smoke test, install 00000000-0000-4000-8000-00000000c0de,
version `smoke-test`, steam "Smoke Test": it goes with the 30-day sweep), a bad install 400, a body that is not a ZIP 400, the
read 401 without a key and with a wrong one, 200 with the desk's, the signed link downloading the same ZIP; with the publishable
key the table and desk_keys answer 401, a file 400 and the bucket's listing nothing.

## Season Shop (2026-12-10)

The user's Season Shop and VIP workshop (https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY, desk card `online-shop`): BOUNTY
for accepted runs, weekly contracts, a seasonal shop of looks, gifts, the Steam link, Ko-fi supporters and the bot's claims.
`SEASON.md` is the contract with the game, Rogue Desk and the Discord bot; `configs/season.json` is the one source of the
catalogue, the rules' numbers, the tiers and the contract pool.

- `scripts/season_sync.py` (stdlib Python): checks season.json (unique ids, known kinds, a whole price on every item on sale
  and none on a hidden one, a set's grants exist, are hidden and of its season, tiers ascending, seasons in order, the
  contract pools) and writes `functions/_shared/season_data.ts` and `migrations/20261210150000_season_catalogue.sql`. The
  same input gives the same bytes. `--check` exits 1 when either file would change (a CRLF checkout's line endings do not
  count), 2 when season.json is wrong.
- `migrations/20261210140000_season.sql`: `versions.bounty`, `players.tag` (unique, Crockford), the `steam_id` unique dropped
  to a plain index; the tables `seasons`, `season_tiers`, `catalogue`, `ledger`, `owned`, `looks`, `payments`,
  `discord_links`, `wiped_runs` (row-level security on, no policies, anon and authenticated revoked). SQL functions for the
  functions' secret key only: `season_wallet_of`, `season_wallet_players`, `season_current`, `season_totals`, `season_eur`,
  `season_tier_for`, `season_wallet_face`, `season_shown`; the steps that must not race, each one transaction with an
  advisory lock on the wallet(s): `season_buy`, `season_gift`, `season_link` (sets `players.steam_id` and moves the holding
  wallet), `season_wipe`; `season_start(p_id, p_at)`; the desk's reads `season_desk_queue`, `season_desk_players`,
  `season_desk_supporters`, `season_discord_tiers`. The public reads `season_looks`, `season_board`, `season_profile`,
  `season_supporters` are security definer with `search_path = public`, executable by anon.
- `migrations/20261210150000_season_catalogue.sql` (generated, idempotent): the seasons (a missing one is inserted `test`,
  starting at the migration; an existing one keeps its start and test mark, only its name, year and end follow), the tiers,
  every catalogue row (upserted, never deleted: owned rows point at them).
- `functions/_shared/season.ts`: the pure rules (tags, wallets, pay, ISO week and the FNV-1a draw, contract progress, tiers,
  the Ko-fi parser, the Steam OpenID URL and checks) and the database steps (`payRun`, `stateOf`, `buy`, `equip`, `gift`,
  `startLink`, `openSteam`, `finishLink`, `storeKofi`, `deskAction`, `discordClaim`), each taking the admin client.
- `functions/season` (the game: state, buy, equip, gift, link), `functions/steam-link` (the browser), `functions/kofi` (Ko-fi's
  webhook), `functions/season-desk` (Rogue Desk and the bot, `x-desk-key`). All four **verify_jwt off**, like the others: the
  game's calls carry the publishable key (not a JWT), steam-link is opened by a browser with no headers, Ko-fi sends none,
  and each checks its own proof (the player's secret, the link code, the Ko-fi token, the desk key).
- `functions/submit`: after the run's insert it calls `payRun` and adds `bounty: {amount, status, why, contracts}` to the 201
  answer; any error there is logged and answers status `none`, never failing the submit.

Where SEASON.md left a choice:
- The draw: slot `s` takes entry `fnv1a32("<s>:<week>") mod` its pool's size (the salt first, so the three draws do not move
  together); slot 2's pool is season.json's bosses, then its lengths; slot 3's is online, daily, style. 2026-W50 is Barry,
  Uroboros and 6 arenas online.
- A first daily: no other daily of the wallet with the same `runs.day` has a lower `runs.id`. The day's limit and the review's
  day count the wallet's `run` rows (paid or held) of the UTC day the run arrived.
- Multipliers are whole hundredths (2.0 is 200/100, 1.10 is 110/100) in integer maths, then rounded down.
- Contract progress: arenas as a character and arenas online are counts (12, 6); a boss or a finish is 0 or 1; daily and
  style are the week's best total (met at 50,000 and 20,000). A contract a holding wallet met is renamed to the Steam
  wallet's ref on linking, so it is not paid twice.
- `tier` in `state` is null for a wallet that never gave, and has `id: null` below Bronze (its `eur` and the next tier show).

Going up, in this order:
1. `python scripts/season_sync.py --check` says up to date.
2. Apply `migrations/20261210140000_season.sql` (name `season`), then `migrations/20261210150000_season_catalogue.sql` (name
   `season_catalogue`). Nothing pays yet: every version's `bounty` is false.
3. Deploy, verify_jwt off: `season`, `steam-link`, `kofi`, `season-desk`, each with its `index.ts` and `_shared/http.ts`,
   `_shared/season.ts`, `_shared/season_data.ts`. Then redeploy `submit` with `_shared/http.ts`, `_shared/receipt.ts`,
   `_shared/season.ts`, `_shared/season_data.ts`.
4. The release steps (SEASON.md "Releasing it"): rerun the sync after any change to season.json and apply what it writes;
   `update public.versions set bounty = true where version = '<version>'` for the version that ships the shop; at the
   public release `select public.season_start(1, now())` (it refuses a season that is not `test`); Ko-fi: the page in EUR,
   its webhook `https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/kofi`, the verification token as the function secret
   `KOFI_VERIFICATION_TOKEN` (until then the kofi function answers 503 and stores nothing).

Live since 2026-12-10 17:10 (steps 1 to 3 and `bounty` on for 0.3.7e): migrations `season` and `season_catalogue` applied,
the four functions deployed and `submit` v5, each checked byte for byte against e0fc225's files; Season 1 is the closed
beta's test season (`season_start` not run). Smoke-tested with the publishable key: every function's error answers, the four
public RPCs (and anon refused on the rest and on the tables), and a throwaway player's `state` (tag, 19 items, 2026-W50's
contracts), `buy`/`gift` refused before linking, `link` and steam-link's redirect to Steam. Ko-fi still answers 503 (no
token yet). Not yet seen live: a run paying BOUNTY, a real Steam sign-in, a buy.

The achievements and the Season Shop Rework, live since 2026-12-12 23:53 (the user: "roll it out but do not make anyone go
back to 0"): migrations `20261210160000_achievements`, `20261211100000_season_rework` and `20261211100100_season_catalogue`
applied in that order (the live list names them `achievements`, `season_rework`, `season_catalogue_rework`); `season` v3,
`submit` v7 and `season-desk` v3 deployed from 7e8402e's files (`<slug>/index.ts` and `_shared/http.ts`, `receipt.ts`,
`season.ts`, `season_data.ts`, `achievements.ts`, `achievements_data.ts`), verify_jwt off, each read back and compared:
`submit` and `season-desk` byte for byte, `season` too except `season.ts`'s last blank line. No reset: ledger rows 1-142
summed per wallet exactly as before, the bought items and looks unchanged, Season 1 still the test season from
2026-12-10 15:39, catalogue 47 rows. Within minutes testers' state asks worked out LADDER for 5-11 Dec and the new
`submit` paid 2026-W50's hard contract twice.

Checked before going up, 2026-12-10: `node --test server/supabase/tests/*.ts` (`season.test.ts`: the pure rules;
`season_db.test.ts`: the database steps against `tests/support/fake_db.ts`, a small stand-in for the supabase-js client);
`tests/season_sql.mjs` ran every migration of this folder on PGlite (Postgres 17 in WebAssembly, stub Supabase roles) and
exercised the SQL functions, the grants (anon reads only the four public RPCs) and both migrations applied twice (its header
says how to run it); `deno check` (Deno 2.9) of all seven functions against the real `npm:@supabase/supabase-js@2` types.
Not checked: the live project's PostgREST (the `arenas:receipt->arenas` select, upsert with `ignoreDuplicates` answering only
the new rows, Supabase's own default grants), a real Steam sign-in and Ko-fi delivery, and concurrency (the advisory locks;
two runs of one wallet arriving at the same instant can both fit under the day's limit, a soft cap by design).
