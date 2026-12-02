-- Rogue Mercenaries' online leaderboards: players and their runs (the plan https://claude.ai/artifact/2tedTkTJJCF2sTyef3NAxN;
-- the user's answers of 2026-12-02: Supabase; a chosen name with an optional Steam link; daily first; two-player runs on
-- boards of their own; the unlocked package never posting; checks on arrival and moderation).
-- Only the functions (the service role) write. Anyone reads the boards through board_entries: never a player's secret or
-- Steam id, a hidden entry or a blocked player's.

-- The mod versions whose records may post (a release adds its own).
create table public.versions (
  version text primary key,
  added_at timestamptz not null default now()
);

-- A player: a random ID made on their PC, the hash of the secret that proves their posts, a chosen name, and a Steam id once
-- linked through Steam's own sign-in (the verified mark).
create table public.players (
  id uuid primary key,
  secret_hash text not null,
  name text not null check (char_length(name) between 2 and 24),
  steam_id text unique,
  verified boolean generated always as (steam_id is not null) stored,
  blocked boolean not null default false,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now()
);

-- A run's record as the mod sent it (rm::RunReceipt), with the fields the boards sort and filter by.
create table public.runs (
  id bigint generated always as identity primary key,
  player_id uuid not null references public.players (id) on delete cascade,
  board text not null check (board in ('daily', 'style', 'runs')),
  day date,
  week date not null,  -- the Monday (UTC) of its week: the weekly boards
  run_id text not null,
  character text not null,
  skin text not null,
  length text not null,
  players smallint not null check (players in (1, 2)),
  online boolean not null default false,
  endless boolean not null default false,
  perks text[] not null default '{}',
  total bigint not null check (total >= 0),
  arenas_cleared integer not null check (arenas_cleared >= 0),
  arena_count integer not null check (arena_count >= 0),
  seconds double precision not null check (seconds >= 0),
  kills bigint not null check (kills >= 0),
  completed boolean not null,
  version text not null,
  receipt jsonb not null,
  hidden boolean not null default false,
  created_at timestamptz not null default now(),
  unique (player_id, run_id),
  check ((board = 'daily') = (day is not null))
);

-- One daily a player a day: the first to arrive counts.
create unique index runs_one_daily_a_day on public.runs (player_id, day) where board = 'daily';
create index runs_daily_board on public.runs (day, total desc) where board = 'daily';
create index runs_week_board on public.runs (board, week, total desc) where board <> 'daily';

-- Reported entries, for whoever moderates.
create table public.reports (
  id bigint generated always as identity primary key,
  run bigint not null references public.runs (id) on delete cascade,
  reason text not null check (char_length(reason) <= 300),
  created_at timestamptz not null default now()
);

-- One-time codes for the Steam sign-in that links a player (fifteen minutes).
create table public.link_codes (
  code text primary key,
  player_id uuid not null references public.players (id) on delete cascade,
  expires_at timestamptz not null
);

alter table public.versions enable row level security;
alter table public.players enable row level security;
alter table public.runs enable row level security;
alter table public.reports enable row level security;
alter table public.link_codes enable row level security;

-- What anyone may read: the runs that are not hidden, and of the players that are not blocked their ID, name and mark.
revoke all on public.versions, public.players, public.runs, public.reports, public.link_codes from anon, authenticated;
grant select (id, name, verified, blocked) on public.players to anon, authenticated;
grant select on public.runs to anon, authenticated;
create policy "players who are not blocked" on public.players for select to anon, authenticated using (not blocked);
create policy "runs that are not hidden" on public.runs for select to anon, authenticated using (not hidden);

-- The boards: every entry anyone may see, with its player's name and mark.
create view public.board_entries with (security_invoker = true) as
select r.id, r.board, r.day, r.week, r.character, r.skin, r.length, r.players, r.online, r.endless, r.perks, r.total,
       r.arenas_cleared, r.arena_count, r.seconds, r.kills, r.completed, r.version, r.created_at,
       p.id as player, p.name, p.verified
from public.runs r
join public.players p on p.id = r.player_id;
grant select on public.board_entries to anon, authenticated;
