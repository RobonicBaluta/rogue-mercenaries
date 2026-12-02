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

## Not built yet

- The Steam sign-in that links a player (Steam's OpenID: no key needed; a one-time code in `link_codes`).
- The daily's draw checked against the day (the server would need the mod's draw, rm/daily.h).
- In the game: sending the profile's outbox (`Profile::leaderboard_outbox`), the notice and switch (on by default, the
  user's pick), the name in SETTINGS, the LEADERBOARDS screen.
- The web board for GitHub Pages; moderation's hide and block.
