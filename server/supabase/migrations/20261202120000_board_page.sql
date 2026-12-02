-- One page of a board for the game's LEADERBOARDS screen (the plan's step 3): each player's best entry on that board,
-- ranked, the first p_limit places and the asking player's own row wherever it is, with how many players the board has.
-- Called through PostgREST (POST /rest/v1/rpc/board_page) with the publishable key; it reads board_entries as the
-- caller, so hidden entries and blocked players stay out as they do there.
--
-- p_board: 'daily', 'style' or 'runs'; p_day: a daily's date; p_length, p_players, p_endless: a filter each (null: any);
-- p_by_arenas: rank by arenas cleared first (endless and two-player runs), else by total first. Ties: more arenas
-- cleared, then the shorter time.
create function public.board_page(
  p_board text,
  p_day date default null,
  p_length text default null,
  p_players smallint default null,
  p_endless boolean default null,
  p_by_arenas boolean default false,
  p_player uuid default null,
  p_limit integer default 20
)
returns table (
  place bigint,
  entries bigint,
  player uuid,
  name text,
  verified boolean,
  "character" text,
  skin text,
  length text,
  players smallint,
  endless boolean,
  total bigint,
  arenas_cleared integer,
  arena_count integer,
  seconds double precision,
  kills bigint,
  completed boolean,
  created_at timestamptz
)
language sql
stable
security invoker
set search_path = ''
as $$
  with pool as (
    select e.*
    from public.board_entries e
    where e.board = p_board
      and (p_day is null or e.day = p_day)
      and (p_length is null or e.length = p_length)
      and (p_players is null or e.players = p_players)
      and (p_endless is null or e.endless = p_endless)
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
  )
  select r.place, r.entries, r.player, r.name, r.verified, r."character", r.skin, r.length, r.players, r.endless, r.total,
         r.arenas_cleared, r.arena_count, r.seconds, r.kills, r.completed, r.created_at
  from ranked r
  where r.place <= greatest(1, least(coalesce(p_limit, 20), 100))
     or (p_player is not null and r.player = p_player)
  order by r.place, r.created_at;
$$;

revoke all on function public.board_page(text, date, text, smallint, boolean, boolean, uuid, integer) from public;
grant execute on function public.board_page(text, date, text, smallint, boolean, boolean, uuid, integer) to anon, authenticated;
