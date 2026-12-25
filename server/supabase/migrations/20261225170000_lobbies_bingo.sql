-- Project Bingo online (2026-12-25, desk project-bingo-online, the Project Bingo online workshop
-- https://claude.ai/artifact/P2KyJvVkshUvBDksrEDrPa, the user's "browse": "BINGO V3 in BROWSE HOSTS, and a line on the host's
-- #online-search card"): the host's Project Bingo version when its run may have Bingo's enemies online.
--   lobbies.bingo   "V3" (the version's short name), '' none or an older game
-- Only the functions' secret key reads or writes it, as the rest of lobbies.

alter table public.lobbies
  add column bingo text not null default '' check (bingo ~ '^(V[0-9]{1,2})?$');
