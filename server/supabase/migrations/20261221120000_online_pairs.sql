-- Online runs on the CO-OP board as one row for the two (2026-12-21, the "Online: the same run as solo" workshop's L, L1 "pair",
-- https://claude.ai/artifact/VAmcKTfqYNKWdALzMfm3mG: "one CO-OP row for the pair, the host's name first, both busts"). Each PC
-- posts its own record of an online run under the run's id (its first arena's epoch, which only the two PCs know), saying in
-- "pair" whether it hosted and its partner's leaderboards id when it knows it (rm::RunReceipt pair_host, partner). Its columns
-- below come from the stored record, so the submit function inserts as before.
--
-- board_view3 is board_view2 with the two records of a pair as one row: the host's record (its numbers, its name first) with
-- the guest's player beside it (partner, partner_name, partner_verified, partner_character, partner_skin, at the end). A pair
-- shows once both records are there and visible (neither hidden nor held, neither player blocked: board_entries' policies)
-- and, where either names the other, they name each other; an online record with "pair" shows only so, never alone. Each
-- duo's best run counts once whoever hosted it (each player's best, as before, for one-player rows); `p_player` finds the
-- rows the player played in, as either. Split-screen runs and online records from before show as in board_view2, which
-- stays as it was for the versions before.
alter table public.runs
  add column pair_host boolean generated always as
    (case when jsonb_typeof(receipt -> 'pair' -> 'host') = 'boolean' then (receipt -> 'pair' ->> 'host')::boolean else false end) stored,
  add column pair_partner text generated always as (nullif(receipt -> 'pair' ->> 'partner', '')) stored,
  add column paired boolean not null generated always as (online and coalesce(jsonb_typeof(receipt -> 'pair') = 'object', false)) stored;

create index runs_pairs on public.runs (run_id) where paired;

create function public.board_view3(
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
  ranked bigint,
  partner uuid,
  partner_name text,
  partner_verified boolean,
  partner_character text,
  partner_skin text
)
language sql
stable
security invoker
set search_path = ''
as $$
  with today as (
    select coalesce(p_day, (now() at time zone 'utc')::date) as d
  ),
  visible as (
    select e.*, r.run_id, r.receipt, r.pair_host, r.pair_partner, r.paired
    from public.board_entries e
    join public.runs r on r.id = e.id
    where e.board = p_board
  ),
  -- Each online run's host record with its guest's: the first guest to arrive that names no one else (and that the host
  -- names, when it names one).
  pairs as (
    select distinct on (h.run_id) h.id, g.player as partner, g.name as partner_name, g.verified as partner_verified,
           g."character" as partner_character, g.skin as partner_skin
    from visible h
    join visible g on g.run_id = h.run_id and g.paired and not g.pair_host and g.player <> h.player
    where h.paired and h.pair_host
      and (h.pair_partner is null or h.pair_partner = g.player::text)
      and (g.pair_partner is null or g.pair_partner = h.player::text)
    order by h.run_id, h.created_at, g.created_at
  ),
  pool as (
    select v.*, pr.partner, pr.partner_name, pr.partner_verified, pr.partner_character, pr.partner_skin,
           case when pr.partner is null then v.player::text
                else least(v.player::text, pr.partner::text) || '+' || greatest(v.player::text, pr.partner::text) end as team
    from visible v
    left join pairs pr on pr.id = v.id
    cross join today t
    where (not v.paired or pr.id is not null)
      and (p_length is null or v.length = p_length)
      and (p_players is null or v.players = p_players)
      and (p_endless is null or v.endless = p_endless)
      and (p_character is null or v."character" = p_character or pr.partner_character = p_character)
      and case coalesce(p_period, 'all')
            when 'today' then coalesce(v.day, (v.created_at at time zone 'utc')::date) = t.d
            when 'week' then v.week = t.d - (extract(isodow from t.d)::integer - 1)
            else true
          end
  ),
  best as (
    select distinct on (pool.team) pool.*
    from pool
    order by pool.team,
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
    select min(r.place) as place from ranked_rows r where p_player is not null and (r.player = p_player or r.partner = p_player)
  )
  select r.place, r.entries, r.id, r.run_id, r.player, r.name, r.verified, r."character", r.skin, r.length, r.players,
         r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds, r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb), r.ascension, r.ranked,
         r.partner, r.partner_name, r.partner_verified, r.partner_character, r.partner_skin
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or (p_player is not null and (r.player = p_player or r.partner = p_player))
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

revoke all on function public.board_view3(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer) from public;
grant execute on function public.board_view3(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer)
  to anon, authenticated;
