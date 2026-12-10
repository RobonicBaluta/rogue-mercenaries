-- Tester logs (2026-12-09, the user's Online: What's Next workshop, https://claude.ai/artifact/59QZtjNUr1USYhLZEJFnJW):
-- T2 "upload" (the game's test builds upload the logs ZIP to this project's private storage), T3 "auto" (every online session's
-- and every crash's, on their own), T4 "card" (the TESTS marks ride along). Only the functions' secret key reads or writes:
-- row-level security on, no policies. The function `upload-logs` writes; `tester-logs` (Rogue Desk, with a desk key) reads.

create table public.tester_logs (
  id uuid primary key,
  code text not null unique,                 -- the short code the tester sees: LOGS SENT · CODE K7Q2
  created_at timestamptz not null default now(),
  install uuid not null,                     -- a random ID the game keeps for this PC (not the leaderboards' player)
  steam text not null default '',
  version text not null default '',
  dll text not null default '',
  kind text not null check (kind in ('session', 'crash', 'previous', 'button')),
  role text not null default '' check (role in ('host', 'guest', '')),
  partner text not null default '',
  lobby text not null default '',            -- the Steam lobby both PCs of a session share
  ended text not null default '',
  arenas integer not null default 0 check (arenas >= 0),
  tests jsonb not null default '[]'::jsonb,  -- [{id: "<card>#<n>", mark: "worked" | "didnt" | "not_tried"}]
  size integer not null check (size > 0),
  path text not null                         -- the file in the bucket tester-logs
);
create index tester_logs_install_time on public.tester_logs (install, created_at);
create index tester_logs_time on public.tester_logs (created_at);
create index tester_logs_lobby on public.tester_logs (lobby) where lobby <> '';
alter table public.tester_logs enable row level security;
revoke all on public.tester_logs from anon, authenticated;

-- The desk's keys, by their SHA-256 only (the key itself is a file beside the Discord bot's token on the user's PC).
create table public.desk_keys (
  hash text primary key check (hash ~ '^[0-9a-f]{64}$'),
  note text not null default '',
  created_at timestamptz not null default now()
);
alter table public.desk_keys enable row level security;
revoke all on public.desk_keys from anon, authenticated;

-- The private bucket: ZIPs only, 10 MB each.
insert into storage.buckets (id, name, public, file_size_limit, allowed_mime_types)
values ('tester-logs', 'tester-logs', false, 10485760, array['application/zip'])
on conflict (id) do nothing;
