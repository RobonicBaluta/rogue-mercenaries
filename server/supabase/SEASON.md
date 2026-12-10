# The Season Shop on the server (BOUNTY, the Steam link, supporters)

The user's answers on the Season Shop and VIP workshop (https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY, desk card
`online-shop`, 2026-12-10). `configs/season.json` is the one source for the catalogue, the rules' numbers, the tiers and
the contract pool: `python scripts/season_sync.py` writes `functions/_shared/season_data.ts` and the catalogue migration
from it. This file is the contract between the server, the game (`core/include/rm/season.h`,
`adapters/re5/src/season_*.{h,cpp}`), Rogue Desk (`tools/bugdesk`, the Season tab) and the Discord bot.

## Words

- **Wallet**: `s:<steamid64>` once a player row is linked to Steam (`players.steam_id`), else `p:<players.id>` (the
  install's holding wallet). Every install linked to one Steam account shares its wallet. Linking moves the holding
  wallet's ledger rows, items, look and payments to the Steam wallet (a look already on the Steam wallet wins).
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
- `catalogue(item text pk, season int, kind text check in (plate,title,badge,colour,album,set), name text, price bigint
  null, grants text[] default '{}', hidden boolean, sort int)`: from season.json (`price` null for hidden items).
- `ledger(id bigserial pk, wallet text, player uuid null, season int, kind text check in (run,daily_bonus,online_bonus,
  contract,purchase,adjust), amount bigint, points bigint default 0, ref text unique, run uuid null references runs on
  delete set null, status text check in (paid,held,refused,wiped), was text null, note text null, created_at, decided_at)`.
  `ref`: `run:<runs.id>` for a run's pay (its bonuses are in the same row's amount; `note` says which), `contract:<week>:<slot>:<wallet>`, `buy:<wallet>:<item>`, `gift:<from>:<to>:<item>`,
  `adjust:<uuid>`.
- `owned(wallet text, item text, season int, via text check in (buy,gift,set), from_wallet text null, at timestamptz,
  wiped boolean default false, primary key (wallet, item))`.
- `looks(wallet text pk, plate text, title text, badge text, colour text, updated_at)`.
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
   `contract` row of `contracts.reward` (paid). The answer's `bounty.contracts` lists the goals met by this run.

## Contracts

`week` = ISO week `YYYY-Www` (UTC). Slot 1 is an `arenas_as` character, slot 2 a `boss` or a `finish` length, slot 3
`online`, `daily` or `style`; the choice is `hash(week)` (FNV-1a 32 of the week text) mod the pool's size, with each
slot's own salt, so every server and test agrees. Progress comes from the wallet's accepted (not hidden) runs whose
`created_at` falls in that week:
- `arenas_as`: sum of `arenas_cleared` of runs with `character` = the id; target 12.
- `boss`: met by any run whose receipt has an arena with `map` = the map name, `boss` true and `cleared` true.
- `finish`: met by a run with `length` = the id and `completed` true.
- `online`: sum of `arenas_cleared` of runs with `online` true; target 6.
- `daily`: met by a daily whose `total` >= 50,000. `style`: met by a style run whose `total` >= 20,000.

## `functions/season` (POST JSON, `apikey` header; the player's `id` and `secret` as in submit)

`{id, secret, action, ...}`. 400 bad body, 404 register first, 403 wrong secret or blocked, 503 no current season
(`state` still answers, with `season: null`).

- `state` -> 200 `{season: {id, name, year, starts_at, ends_at, test} | null, tag, linked, wallet: {balance, earned,
  lifetime, held, today, day_full}, tier: {id, name, eur, next_id, next_eur} | null, look: {plate, title, badge, colour},
  owned: [{item, season, via}], shop: [{item, kind, name, price, season, sort}], contracts: {week, ends_at, goals:
  [{slot, text, target, progress, done, reward}]}, gifts_left}`.
  `balance`: the season's paid rows (purchases negative); `earned`: the season's paid run/bonus/contract/adjust rows;
  `lifetime`: every season's `earned`; `held`: rows waiting for review; `today`: run pay this UTC day. `shop`: the current
  season's catalogue rows that are not hidden, by `sort`.
- `buy {item}` -> 200 `{balance, owned}`; 403 `{why: "link"}` not linked to Steam; 404 no such item; 409 owned already;
  402 not enough; 410 not on sale (another season or hidden). A set gives its `grants` too (`via: set`).
- `equip {slot: plate|title|badge|colour, item: id|null}` -> 200 `{look}`; 403 not owned (or wiped); 400 the item is
  not of that slot's kind. Linking is not needed to equip.
- `gift {item, to_player: uuid}` (the game: the partner's board id from the lobby's look; Steam's lobby data is public, so
  it never carries the tag) or `gift {item, to: tag}` -> 200 `{balance}`; 403 `{why: "link"}`; 404 no such player or tag;
  409 the other wallet owns it; 422 a set
  is not giftable, or the giver's own wallet; 402 not enough; 429 `gifts_per_day` reached (UTC day).
- `link` -> 200 `{code, url, expires_at}`: a fresh `link_codes` row (8 characters, 10 minutes) and
  `url` = `https://<host>/functions/v1/steam-link?c=<code>`.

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
  seasons int[], summits int[])`: each player's wallet's look (wiped items read as none), supporter tier id, the
  seasons it earned in and the seasons whose `set` it owns. At most 100 players.
- `season_board(p_kind text 'season'|'lifetime', p_player uuid, p_limit int)` -> rows `(place int, player uuid, name text,
  amount bigint, mine boolean)`: wallets ranked by the current season's `earned` (or `lifetime`), each shown by its most
  recently updated player row's name and id; the top `p_limit` and the asking player's own wallet's row.
- `season_profile(p_player uuid)` -> one row `(name text, tag_shown boolean false, lifetime bigint, earned bigint,
  seasons jsonb [{id, name, year, earned, summit}], tier text, runs int, since timestamptz)`.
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

## Releasing it

1. `python scripts/season_sync.py` after any change to `configs/season.json`; apply the migration it writes.
2. `update public.versions set bounty = true where version = '<version>'` for the version that ships it.
3. At the public release: `select public.season_start(1, now())` (clears the closed beta's Season 1 and starts it).
4. Ko-fi: the user makes the page (EUR), sets its webhook URL to `https://<host>/functions/v1/kofi` and stores the
   verification token as the function secret `KOFI_VERIFICATION_TOKEN` (Supabase dashboard, Edge Functions, Secrets).
