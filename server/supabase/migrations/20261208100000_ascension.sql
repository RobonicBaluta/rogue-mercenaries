-- Ascension (the user's Ascension Workshop, answered 2026-12-07, https://claude.ai/artifact/1ekgJvztxGBpNhNhN2qHPm): a run's
-- level comes in its record (rm::RunReceipt "ascension", 0.3.7 on; a record without one is level 0), and the boards rank
-- its score raised 10% a level (the user's pick "Score, raised by the level": "One ranking by score, each level adding
-- 10%: a level 7 run's 544,870 counts as 926,279"). Both columns come from the stored record, so the submit function
-- inserts as before. board_view2 is board_view ranked by the raised score, each row with its level and raised score;
-- board_view stays for the versions before (0.3.4h to 0.3.6e), ranking by the score alone.
alter table public.runs
  add column ascension integer generated always as (coalesce((receipt ->> 'ascension')::integer, 0)) stored,
  add column ranked bigint generated always as
    (round(total * (1 + 0.1 * coalesce((receipt ->> 'ascension')::integer, 0)))::bigint) stored;

create index runs_week_ranked on public.runs (board, week, ranked desc);

-- The boards' entries, with each run's level and raised score (added at the end: the view's columns stay where they were).
create or replace view public.board_entries with (security_invoker = true) as
select r.id, r.board, r.day, r.week, r.character, r.skin, r.length, r.players, r.online, r.endless, r.perks, r.total,
       r.arenas_cleared, r.arena_count, r.seconds, r.kills, r.completed, r.version, r.created_at,
       p.id as player, p.name, p.verified, r.ascension, r.ranked
from public.runs r
join public.players p on p.id = r.player_id;
grant select on public.board_entries to anon, authenticated;

-- board_view by the raised score: each player's best run by it (ties to more arenas, then the shorter time), ranked by it;
-- p_by_arenas still ranks by arenas cleared first (endless). The same parameters and rows as board_view, plus each row's
-- `ascension` and `ranked` at the end.
create function public.board_view2(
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
  arenas jsonb,
  ascension integer,
  ranked bigint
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
             pool.ranked desc, pool.arenas_cleared desc, pool.seconds asc, pool.created_at asc
  ),
  ranked_rows as (
    select rank() over (order by case when p_by_arenas then b.arenas_cleared else 0 end desc,
                                 b.ranked desc, b.arenas_cleared desc, b.seconds asc) as place,
           count(*) over () as entries,
           b.*
    from best b
  ),
  mine as (
    select min(r.place) as place from ranked_rows r where p_player is not null and r.player = p_player
  )
  select r.place, r.entries, r.id, r.run_id, r.player, r.name, r.verified, r."character", r.skin, r.length, r.players,
         r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds, r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb), r.ascension, r.ranked
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or (p_player is not null and r.player = p_player)
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

revoke all on function public.board_view2(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer) from public;
grant execute on function public.board_view2(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer)
  to anon, authenticated;
