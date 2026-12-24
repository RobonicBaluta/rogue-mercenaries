-- Better join's Discord half (2026-12-24, desk better-join, the Better join workshop
-- https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD): the host's LB POST ON DISCORD posts any lobby (FRIENDS ONLY too) with a
-- JOIN link, moves its card to the newest and pings the opt-in Co-op ping role at most once per host every 15 minutes.
--   lobbies.listed     false: FRIENDS ONLY (posted only by its host's LB; never in the counts)
--   lobbies.host       the host's Steam id, only while the lobby is posted: the JOIN link's steam://joinlobby/21690/<lobby>/<host>
--   lobbies.pushed_at  the host's last LB (the bot moves the card to the newest)
--   lobbies.ping_at    = pushed_at when that push pings the role
--   lobby_pings        each host's last ping (rows older than an hour swept on the next push)
--   lobby_clicks       a JOIN link's last click from a place (the caller's address as an HMAC under the project's secret, as
--                      lobbies.client): a game Steam starts for that lobby (its id dropped by RE5's Launcher.exe) asks which;
--                      rows older than 10 minutes swept on the next click
-- Only the functions' secret key reads or writes them: row-level security on, no policies (as lobbies).

alter table public.lobbies
  add column listed boolean not null default true,
  add column host text check (host is null or host ~ '^[0-9]{17}$'),
  add column pushed_at timestamptz,
  add column ping_at timestamptz;

create table public.lobby_pings (
  host text primary key check (host ~ '^[0-9]{17}$'),
  at timestamptz not null default now()
);
alter table public.lobby_pings enable row level security;
revoke all on public.lobby_pings from anon, authenticated;

create table public.lobby_clicks (
  client text primary key check (client ~ '^[0-9a-f]{64}$'),
  lobby text not null check (lobby ~ '^[0-9]{15,20}$'),
  at timestamptz not null default now()
);
alter table public.lobby_clicks enable row level security;
revoke all on public.lobby_clicks from anon, authenticated;
