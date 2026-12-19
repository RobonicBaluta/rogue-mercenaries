-- Public Rogue lobbies (2026-12-19, desk online-2, the Online: The Next Things workshop, F1 "post": a hosts count on ONLINE
-- CO-OP, Quick Join that hosts when nobody is, and the Discord post per public lobby through the server and the bot, L1).
-- The game's public host keeps its row up (functions/lobbies "up" every 60 s, "down" when it ends); a row unseen 150 s is
-- gone. Only the functions' secret key reads or writes: row-level security on, no policies. Nothing here is personal but the
-- host's Steam name, and only when they let the Discord bot post their lobby with it, and `client`: the caller's address as an
-- HMAC under the project's secret (one place holds at most 3 live lobbies), gone with the row (10 minutes unseen at most).

create table public.lobbies (
  lobby text primary key check (lobby ~ '^[0-9]{15,20}$'),  -- the Steam lobby id
  token_hash text not null check (token_hash ~ '^[0-9a-f]{64}$'),  -- the SHA-256 of the host's own random token
  client text check (client is null or client ~ '^[0-9a-f]{64}$'),  -- the caller's place (an HMAC of its address), for the cap
  build text not null check (char_length(build) <= 220),  -- LobbyCompatibilityTag: the same one plays together
  version text not null check (char_length(version) <= 16),
  test_build boolean not null default false,
  state text not null check (state in ('open', 'full', 'playing')),
  arena integer not null default 0 check (arena between 0 and 999),
  stage integer check (stage between 0 and 999),
  arenas integer not null default 0 check (arenas between 0 and 99),
  ascension integer not null default 0 check (ascension between 0 and 99),
  wear text not null default '' check (char_length(wear) <= 100),
  post boolean not null default false,  -- the host let the Discord bot post it
  name text check (name is null or char_length(name) <= 32),  -- only with post, and only when they chose their name on it
  started_at timestamptz not null default now(),
  seen_at timestamptz not null default now()
);
create index lobbies_seen on public.lobbies (seen_at);
create index lobbies_client on public.lobbies (client, seen_at);
alter table public.lobbies enable row level security;
revoke all on public.lobbies from anon, authenticated;
