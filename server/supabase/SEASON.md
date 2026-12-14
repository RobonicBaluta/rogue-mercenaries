# The Season Shop on the server (BOUNTY, the Steam link, supporters)

The user's answers on the Season Shop and VIP workshop (https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY, desk card
`online-shop`, 2026-12-10). `configs/season.json` is the one source for the catalogue, the rules' numbers, the tiers and
the contract pool: `python scripts/season_sync.py` writes `functions/_shared/season_data.ts` and the catalogue migration
from it. This file is the contract between the server, the game (`core/include/rm/season.h`,
`adapters/re5/src/season_*.{h,cpp}`), Rogue Desk (`tools/bugdesk`, the Season tab) and the Discord bot.

## Words

- **Wallet**: `s:<steamid64>` once a player row is linked to Steam (`players.steam_id`), else `p:<players.id>` (the
  install's holding wallet). Every install linked to one Steam account shares its wallet. Linking moves the holding
  wallet's ledger rows, items, look and payments to the Steam wallet (a look already on the Steam wallet wins, slot by slot).
- **Season**: a row of `seasons`. The current season is the one with `starts_at <= now() < ends_at`. A season that is
  `test` is the closed beta's: `season_start(id, at)` (run by the release that ships it) deletes its ledger rows, items,
  looks of its items and contract rows, sets `starts_at` and clears `test`.
- **Tag**: `RM-` and 5 characters of Crockford base32 (`0-9A-Z` without I, L, O, U), unique, given to a player row the
  first time it asks for its state; shown in MOD SETTINGS; a supporter writes it in the Ko-fi message.

## Tables (migration `<ts>_season.sql`)

- `versions.bounty boolean not null default false`: a version pays only when true (each release that ships the shop sets
  it, as it lists the version).
- `players`: `tag text unique`; the `unique` on `steam_id` becomes a plain index (a PC and a Deck share one account).
- `seasons(id int pk, name text, year int, starts_at timestamptz, ends_at timestamptz, test boolean)`. Season 1 is
  inserted test, starting at the migration, ending `2027-03-01T00:00:00Z`.
- `catalogue(item text pk, season int, kind text check in (plate,title,badge,colour,album,set,finish), name text, price
  bigint null, grants text[] default '{}', hidden boolean, sort int, gun text, finish text, available_from timestamptz)`:
  from season.json (`price` null for hidden items; `gun` and `finish` only on a finish; `available_from` the item's
  `from`, null on sale from the season's start). Migration `20261211100000_season_rework.sql` added the finish kind and
  the last three columns.
- `ledger(id bigserial pk, wallet text, player uuid null, season int, kind text check in (run,daily_bonus,online_bonus,
  contract,purchase,adjust), amount bigint, points bigint default 0, ref text unique, run uuid null references runs on
  delete set null, status text check in (paid,held,refused,wiped), was text null, note text null, created_at, decided_at)`.
  `ref`: `run:<runs.id>` for a run's pay (its bonuses are in the same row's amount; `note` says which), `contract:<week>:<slot>:<wallet>`, `buy:<wallet>:<item>`, `gift:<from>:<to>:<item>`,
  `adjust:<uuid>`.
- `owned(wallet text, item text, season int, via text check in (buy,gift,set,achievement,event,earned), from_wallet text
  null, at timestamptz, wiped boolean default false, primary key (wallet, item))`.
- `looks(wallet text pk, plate text, title text, badge text, colour text, finishes jsonb default '{}', updated_at)`:
  `finishes` the gun finishes worn, one a gun (`{"m92f": "w1-fin-m92f-gold"}`). `pc jsonb default '{}'` (migration
  `20261214120000_wardrobe_boards.sql`, desk card wardrobe): the achievements' looks the wallet's PC wears, slot by slot
  (`{"title": "ach-car-kills-title"}`), written only by `wear_pc` after its check.
- `payments(id text pk, at timestamptz, amount numeric(10,2), currency text, kind text, monthly boolean, from_name text,
  public boolean, message text, tag text null, wallet text null, status text check in (assigned,unassigned,refunded,
  ignored), raw jsonb, decided_at)`: Ko-fi's `kofi_transaction_id` is the id.
- `discord_links(tag text pk, discord_user text unique, at)`: the bot's `/supporter` claims.

Row-level security on every new table, no policies, `anon`/`authenticated` revoked: only the functions' secret key reads
or writes; the public reads go through the `security definer` RPCs below.

## Paying a run (in `submit`, after its insert)

`functions/_shared/season.ts` `payRun(admin, player, runRow, receipt)`; never fails the submit: an error is logged and the
answer is still 201. The answer gains `bounty: {amount, status: "paid"|"held"|"none", why}`; old clients ignore it.

1. Nothing (`none`) unless the version has `bounty`, a season is current and the player is not blocked.
2. Points: `runs.ranked` (the score raised by Ascension) for `runs`, `total` for `daily` and `style`.
3. Pay = points; a daily that is the wallet's first daily of that UTC day x `daily_first_mult` (2); an online two-player
   run x `online_mult` (1.10). Rounded down.
4. The day's limit: the wallet's `run` rows of that UTC day (paid or held) add up to `paid_today`; the part of this pay
   that fits under `day_full` (2,000,000) is paid in full, the rest at `past_day_full` (0.25).
5. Review: status `held` when points > `review_run` (1,000,000) or the wallet's points that UTC day, this run included,
   > `review_day` (3,000,000); else `paid`. One `ledger` row, `ref` `run:<runs.id>`.
6. Contracts: after the run's row, the week's three goals are checked for the wallet (below); each newly met goal adds a
   `contract` row of its tier's `reward` (paid). The answer's `bounty.contracts` lists the goals met by this run.
7. Earned items: a hidden item with `earn` (season.json; the Uroboros M92F: `{"boss": "Volcano", "ascension": 10}`) is
   given (`owned.via = 'earned'`) the first time an accepted run's record cleared that map's boss arena at that Ascension
   or higher, held runs included (a look only; a desk wipe takes it with the season's other items). The answer's
   `bounty.earned` lists them (`[{item, name}]`).

## Contracts

The Season Shop Rework's tiers (2026-12-11: easy 250,000, medium 750,000, hard 2,000,000; no goal a Short run meets by
itself), `contracts.tiers` in season.json. `week` = ISO week `YYYY-Www` (UTC). Slot n takes goal `fnv1a32("n:week")` mod
its tier's goals; an `arenas_as` goal then takes its character by `fnv1a32("nc:week")`, so every server and test agrees.
Today: easy = 12 arenas as a character, 6 arenas online, 50,000 in a daily or 20,000 in a STYLE RUN; medium = beat Uroboros
Mkono, Uroboros Aheri or Jill (the arena-8 bosses), or finish a Long run; hard = beat Uroboros Wesker, finish a Marathon at
Ascension 5, or clear 20 arenas online. Progress comes from the wallet's accepted (not hidden) runs whose `created_at` falls
in that week:
- `arenas_as`: sum of `arenas_cleared` of runs with `character` = the id.
- `boss`: met by any run whose receipt has an arena with `map` = the map name, `boss` true and `cleared` true.
- `finish`: met by a run with `length` = the id, `completed` true and `ascension` at the goal's or higher (0 any).
- `online`: sum of `arenas_cleared` of runs with `online` true.
- `daily` and `style`: the best `total` of a run on that board.
The state's goals carry their `tier` (easy, medium, hard).

## `functions/season` (POST JSON, `apikey` header; the player's `id` and `secret` as in submit)

`{id, secret, action, ...}`. 400 bad body, 404 register first, 403 wrong secret or blocked, 503 no current season
(`state` still answers, with `season: null`).

- `state` -> 200 `{season: {id, name, year, starts_at, ends_at, test} | null, tag, linked, wallet: {balance, earned,
  lifetime, held, today, day_full}, tier: {id, name, eur, next_id, next_eur} | null, look: {plate, title, badge, colour},
  owned: [{item, season, via}], shop: [{item, kind, name, price, season, sort}], contracts: {week, ends_at, goals:
  [{slot, tier, text, target, progress, done, reward}]}, gifts_left}`. A shop row of a finish has `gun` and `finish`; a row
  of a later drop has `from` (ISO 8601 UTC; the game shows it locked until then and NEW for 14 days after). `look` has
  `finishes` (`{gun: item}`, only owned ones).
  `balance`: the season's paid rows (purchases negative); `earned`: the season's paid run/bonus/contract/adjust rows;
  `lifetime`: every season's `earned`; `held`: rows waiting for review; `today`: run pay this UTC day. `shop`: the current
  season's catalogue rows that are not hidden, by `sort`.
- `buy {item}` -> 200 `{balance, owned}`; 403 `{why: "link"}` not linked to Steam; 404 no such item; 409 owned already;
  402 not enough; 410 not on sale (another season or hidden); 425 `{why: "soon", from}` a later drop, not on sale yet. A
  set gives its `grants` too (`via: set`).
- `equip {slot: plate|title|badge|colour, item: id|null}` -> 200 `{look}`; 403 not owned (or wiped); 400 the item is
  not of that slot's kind. Linking is not needed to equip.
- `equip {slot: "finish", gun, item: id|null}` -> 200 `{look}`: the gun's finish (one a gun), or none; 403 not owned (or
  wiped); 400 not a finish of that gun.
- `gift {item, to_player: uuid}` (the game: the partner's board id from the lobby's look; Steam's lobby data is public, so
  it never carries the tag) or `gift {item, to: tag}` -> 200 `{balance}`; 403 `{why: "link"}`; 404 no such player or tag;
  409 the other wallet owns it; 422 a set
  is not giftable, or the giver's own wallet; 402 not enough; 429 `gifts_per_day` reached (UTC day).
- `wear_pc {look: {plate?, title?, badge?, colour?}, claims?}` (desk card wardrobe, 2026-12-14, the user: "the wardrobe
  should be applied to the leaderboards too") -> 200 `{pc, refused}`: the achievements' looks the PC wears, which
  `season_looks` shows over the season's. The claims are stored first (as `state`'s); each look is kept only when it is
  one of `PC_LOOKS` (achievements_data.ts), worn in its slot, and the wallet's claims reach every tier it needs; the rest
  are `refused` (a season item never passes: `equip` wears those). Replaces the whole `pc` (`look: {}` or null takes all
  off). No season or Steam link needed. 400 a look that is no object. `state` answers `pc` (the stored ones; left out
  when the database has no `looks.pc` yet, so the game never sends). The game sends after each wear (or a CAREER badge
  climbing a metal) and once a session when `pc` is empty and it wears some; a wallet's other PC starting up never takes
  them off (the last wear wins). `season_link` moves `pc` with the look, slot by slot: the Steam wallet's own win.
- `link` -> 200 `{code, url, expires_at}`: a fresh `link_codes` row (8 characters, 10 minutes) and
  `url` = `https://<host>/functions/v1/steam-link?c=<code>`.
- `state` also takes `claims: {<achievement id>: tier}` and answers `achievements: {earned: [{id, times, at}], rarity:
  {<id>: share 0..1}, players, missions: [{id, progress, done}], points} | null` (null when that part fails: the shop
  still answers). See "Achievements" below.

## `functions/steam-link` (GET, opened in a browser; no headers)

- `?c=<code>`: an unknown or expired code answers 410 plain text; else 302 to Steam's OpenID
  (`https://steamcommunity.com/openid/login`, `openid.ns` 2.0, `mode` checkid_setup, `claimed_id` and `identity`
  identifier_select, `return_to` = this function with `c` and `back=1`, `realm` = this function's origin).
- `?c=<code>&back=1&openid.*`: checks the assertion with Steam (`openid.mode=check_authentication` POSTed back,
  `is_valid:true`), takes the 17-digit id from `openid.claimed_id`, sets `players.steam_id`, moves the holding wallet,
  deletes the code, answers 200 plain text: "Steam linked. Go back to the game." (Supabase serves function HTML as
  text/plain, so plain text it is.)

## `functions/kofi` (POST form `data=<json>`, from Ko-fi's webhook)

Checks `verification_token` against the secret `KOFI_VERIFICATION_TOKEN` (absent: 503, nothing stored). Stores the payment
once by `kofi_transaction_id` (a repeat answers 200). The tag is the first `RM-?XXXXX` in `message` (case ignored);
`wallet` is that tag's player's wallet, else `unassigned`. Answers 200 to Ko-fi in every stored case.
Tier: the sum of a wallet's `assigned` payments in EUR (another currency counts as its number, and the desk shows it):
the highest `tiers[].eur` reached.

## Public reads (`/rest/v1/rpc/...`, `apikey` header, security definer, nothing secret)

- `season_looks(p_players uuid[])` -> rows `(player uuid, plate text, title text, badge text, colour text, tier text,
  seasons int[], summits int[], finishes jsonb)`: each player's wallet's look (wiped items read as none), supporter tier
  id, the seasons it earned in, the seasons whose `set` it owns and the gun finishes it wears. At most 100 players. A slot
  the PC's achievements' looks fill (`looks.pc`, `wear_pc`) shows that one over the season's.
- `season_board(p_kind text 'season'|'lifetime'|'achievements', p_player uuid, p_limit int)` -> rows `(place int, player
  uuid, name text, amount bigint, mine boolean)`: wallets ranked by the current season's `earned` (or `lifetime`, or
  their server-checked achievement points, `ach_earned` alone), each shown by its most recently updated player row's name
  and id; the top `p_limit` and the
  asking player's own wallet's row.
- `season_profile(p_player uuid)` -> one row `(name text, tag_shown boolean false, lifetime bigint, earned bigint,
  seasons jsonb [{id, name, year, earned, summit}], tier text, runs int, since timestamptz, points bigint)`; `points` the
  server-checked ones alone (others see the card).
- `season_supporters()` -> rows `(name text, tier text)`: wallets with a tier and at least one public payment, by tier
  then name.

## `functions/season-desk` (POST JSON, `apikey` and `x-desk-key` headers; Rogue Desk and the bot)

The key is checked as `tester-logs` does (SHA-256 in `desk_keys`). 401 without a known key.

- `queue` -> `{rows: [{id, wallet, player, name, board, total, ranked, points, amount, character, length, online,
  arenas_cleared, kills, seconds, version, created_at, receipt}]}`: held rows, oldest first.
- `decide {id, ok}` -> `{status}`: held -> paid (ok) or refused.
- `players {q}` -> `{rows: [{wallet, names: [..], tags: [..], steam_id, balance, earned, lifetime, held, tier, blocked,
  wiped}]}`: by name or tag (case ignored), at most 30.
- `wipe {wallet, undo}` -> `{wallet, rows}`: wipe: the current season's ledger rows of the wallet become `wiped` (`was`
  keeps the old status), its current-season items `wiped`, its players' runs of this season `hidden`; undo puts each back.
- `payments` -> `{rows: [...]}`: the last 200, unassigned first. `assign {id, tag}`, `refund {id}`, `ignore {id}` -> the row.
- `supporters` -> `{rows: [{wallet, names, tags, eur, tier, discord_user}]}`.
- `discord_claim {tag, discord_user}` -> `{tier}`; 404 no such tag; 409 the tag is claimed by another user (the desk can
  free it with `discord_unclaim {tag}`).
- `discord_tiers` -> `{rows: [{discord_user, tier}]}`: every claim with its wallet's tier (null when none).

## Achievements (migration `20261210160000_achievements.sql`, `functions/_shared/achievements.ts`)

The user's answers on the Achievements workshop (2026-12-10, https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z). One
source: `configs/achievements.json`; `python scripts/achievements_sync.py` writes `_shared/achievements_data.ts` (points by
metal, every PC-counted id's metals by tier, the looks they give with their claims (`PC_LOOKS`), the server's checks, the holiday events).

- The PC counts CAREER, FEATS, SECRETS and CHARACTERS and sends what it has with each `state` ask (`claims`); only known
  ids at a whole tier count, each kept at the highest tier any of the wallet's PCs sent (`ach_claims`, with its points).
  They never reach the ACHIEVEMENTS board or the profile card others see (the workshop: "the board can only count the
  server-checked ones"): only the server's own (below) do, and give WARDROBE items. The looks they give mark a name on
  the boards since the desk card wardrobe (2026-12-14): `wear_pc` keeps the ones the claims have. The
  claims count for rarity and for the player's own total (`state`'s `points`: claims and the server's).
- The server checks LADDER and its SECRET, lazily on the first `state` ask after a day or season closes (a day an hour
  after its end, when the receipt stops taking its dailies; up to 7 days late; every row read page by page past
  PostgREST's 1,000). `ach_checked` marks each done once its work is (a failure part way is worked out again; the awards
  are kept once each, so nothing is given twice):
  - a closed day's daily board (best per wallet, a PC and a Deck one place, blocked players out): first `lad-champ`, top 3
    `lad-podium`, top 10 `lad-ten`, top 100 kept in `ach_day_top`; seven days in a row in it `lad-regular` (each 7th);
    a better score than the developer's on a daily they played `sec-dev` (the developer's player id:
    `insert into public.ach_settings (key, value) values ('developer', '<players.id>')`);
  - a season over (not a test one): its BOUNTY top 10 `lad-season`, first `lad-one` (purchases not counted);
  - record boards at once, each in the game's own order (board_view2): first on a length's solo board (by score, then
    arenas, then time; endless runs left out) `lad-class`, on CO-OP (arenas cleared first) `lad-team`, on the style board
    `lad-show`; the first won run at Ascension 15 `lad-first` (one wallet ever).
  Each award is a row of `ach_awards` (wallet, id, ref: the day, `season:<id>` or `once`); `ach_earned` counts the times
  (the repeating ones each time) and its points once. The first time brings the achievement's title and badge (hidden
  catalogue items, `owned.via = 'achievement'`).
- Holiday events (`EVENTS`; the first: Winter holidays, 20 Dec to 6 Jan): each mission's progress from the wallet's
  players' runs inside the window (`kills`, `clean_arenas`, `dailies`, `online_arenas`, `bosses`, `style_score`); one
  done pays its BOUNTY once (ledger kind `event`, ref `event:<mission>:<wallet>`, into the event's season), up to 7 days
  after the end (late runs); all done give the event's title and badge (`via = 'event'`). A missed event never comes back.
- Rarity: `ach_rarity()` (the functions' key only): how many wallets have each id, of how many have any.
- A Steam link moves the holding wallet's achievements with its ledger and items (the trigger `ach_follow_link` on
  `players.steam_id`): claims at the higher tier, each award once, the times counted again, the daily tops and the
  event's missions done (their BOUNTY moved with the ledger: never paid twice).
- `season_start` of the first season also clears its test time's achievements with its items (`ach_awards`,
  `ach_earned`, `ach_day_top`, `event_done`); the PC's claims and the days already worked out stay.

## Releasing it

1. `python scripts/season_sync.py` after any change to `configs/season.json`; apply the migration it writes.
   `python scripts/achievements_sync.py` after any change to `configs/achievements.json` (its titles and badges are
   season.json's hidden items); apply `20261210160000_achievements.sql` after the season's two. The Season Shop Rework
   (2026-12-11) adds `20261211100000_season_rework.sql` and the new catalogue `20261211100100_season_catalogue.sql`
   (season_sync writes that one now; the older catalogue file stays as history): apply them after the achievements one,
   then deploy `season`, `submit` and `season-desk` (they carry the achievements' parts too). None of the three changes a
   balance, an item or a look: the testers keep their BOUNTY under the new prices (the user, 2026-12-12: "roll it out but
   do not make anyone go back to 0", over the workshop's "the test season starts over at 0"; there is no restart
   function). `tests/season_sql.mjs` "the rollout on the live season" applies them on a live-like database and checks it.
2. `update public.versions set bounty = true where version = '<version>'` for the version that ships it.
3. At the public release: `select public.season_start(1, now())` (clears the closed beta's Season 1 and starts it):
   it clears (season_clear) the season's ledger rows, items, the looks of its items (finishes too), its wipes' records
   and, for the first season, the test time's achievements. Only when the user says the real season starts.
4. Ko-fi: the user makes the page (EUR), sets its webhook URL to `https://<host>/functions/v1/kofi` and stores the
   verification token as the function secret `KOFI_VERIFICATION_TOKEN` (Supabase dashboard, Edge Functions, Secrets).
