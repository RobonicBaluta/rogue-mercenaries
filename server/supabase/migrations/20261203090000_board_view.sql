-- The refined LEADERBOARDS (the user's Leaderboards Refined canvas, 2026-12-02, https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J,
-- and "start now"): board_page with a period (today, this week, all time), a character filter, the rows around the asking
-- player's own, and each row's run: its id, the hits taken, the perks, the version, when it was posted and every arena
-- (map, boss, points, time, kills, hits), so the game previews and opens a run without another call. board_page stays for
-- the versions before (0.3.4b to 0.3.4g).
--
-- p_period: 'today' (a daily's own day, else the UTC day it was posted), 'week' (the week's Monday, as runs.week) or 'all';
-- p_day: today's UTC date as the game sees it (null: the server's); p_character: one character's runs (null: all);
-- p_around: also the places this many above and below the asking player's own (0: none, at most 10). The rest as
-- board_page: p_board, p_length, p_players, p_endless filter; p_by_arenas ranks by arenas cleared first; ties go to more
-- arenas, then the shorter time; the first p_limit places (at most 100) and the asking player's own row.
create function public.board_view(
  p_board text,
  p_period text default 'all',
  p_day date default null,
  p_length text default null,
  p_players smallint default null,
  p_endless boolean default null,
  p_by_arenas boolean default false,
  p_character text default null,
  p_player uuid default null,
  p_limit integer default 10,
  p_around integer default 0
)
returns table (
  place bigint,
  entries bigint,
  run bigint,
  run_id text,
  player uuid,
  name text,
  verified boolean,
  "character" text,
  skin text,
  length text,
  players smallint,
  endless boolean,
  perks text[],
  total bigint,
  arenas_cleared integer,
  arena_count integer,
  seconds double precision,
  kills bigint,
  hits bigint,
  completed boolean,
  version text,
  created_at timestamptz,
  arenas jsonb
)
language sql
stable
security invoker
set search_path = ''
as $$
  with today as (
    select coalesce(p_day, (now() at time zone 'utc')::date) as d
  ),
  pool as (
    select e.*, r.run_id, r.receipt
    from public.board_entries e
    join public.runs r on r.id = e.id
    cross join today t
    where e.board = p_board
      and (p_length is null or e.length = p_length)
      and (p_players is null or e.players = p_players)
      and (p_endless is null or e.endless = p_endless)
      and (p_character is null or e."character" = p_character)
      and case coalesce(p_period, 'all')
            when 'today' then coalesce(e.day, (e.created_at at time zone 'utc')::date) = t.d
            when 'week' then e.week = t.d - (extract(isodow from t.d)::integer - 1)
            else true
          end
  ),
  best as (
    select distinct on (pool.player) pool.*
    from pool
    order by pool.player,
             case when p_by_arenas then pool.arenas_cleared else 0 end desc,
             pool.total desc, pool.arenas_cleared desc, pool.seconds asc, pool.created_at asc
  ),
  ranked as (
    select rank() over (order by case when p_by_arenas then b.arenas_cleared else 0 end desc,
                                 b.total desc, b.arenas_cleared desc, b.seconds asc) as place,
           count(*) over () as entries,
           b.*
    from best b
  ),
  mine as (
    select min(r.place) as place from ranked r where p_player is not null and r.player = p_player
  )
  select r.place, r.entries, r.id, r.run_id, r.player, r.name, r.verified, r."character", r.skin, r.length, r.players,
         r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds, r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb)
  from ranked r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or (p_player is not null and r.player = p_player)
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

revoke all on function public.board_view(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer) from public;
grant execute on function public.board_view(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer)
  to anon, authenticated;

-- A run reported from the game's run card (Y): who reported it, once a player a run (functions/report).
alter table public.reports add column reporter uuid references public.players (id) on delete cascade;
create unique index reports_one_a_player on public.reports (run, reporter);
