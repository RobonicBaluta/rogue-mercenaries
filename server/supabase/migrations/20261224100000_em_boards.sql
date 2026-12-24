-- Enhanced Movement on the boards (2026-12-24, desk enhanced-movement, the Enhanced Movement in runs workshop
-- https://claude.ai/artifact/5Az4uLtpqPjQiEgTJM8z5P; the user's answers: "A board of their own: BOARDS gets a WITH EM / WITHOUT
-- EM filter, and each side ranks on its own", and for its follow-up, "whatever I said in the questionnaire goes": the places
-- that win something come from each side on its own).
--
-- `runs.em`: the run's record says Enhanced Movement was in the game (the receipt's `enhanced_movement`, sent from the build
-- of 2026-12-23 on; a record without it, every version before, is WITHOUT EM). Generated from the stored record, as
-- `ascension` and `paired` are: the submit function inserts as before.
alter table public.runs
  add column em boolean generated always as (
    coalesce(case when jsonb_typeof(receipt -> 'enhanced_movement') = 'boolean' then (receipt ->> 'enhanced_movement')::boolean end, false)
  ) stored;

-- board_view4: board_view3 with `p_em` (null: every run, ALL; true: WITH EM; false: WITHOUT EM), each side ranked on its own (a
-- person's best run on that side, places counted on that side), and each row's `em`. An online pair is WITH EM when either
-- record says so (each PC sends its own). board_view3 and the ones before stay for the versions that ask them (every run).
create or replace function public.board_view4(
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
  p_around integer default 0,
  p_em boolean default null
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
  partner_skin text,
  em boolean
)
language sql
stable
security invoker
set search_path = ''
as $$
  with today as (
    select coalesce(p_day, (now() at time zone 'utc')::date) as d
  ),
  people as (
    select b.player, b.person from private.board_people() b
  ),
  visible as (
    select e.*, r.run_id, r.receipt, r.pair_host, r.pair_partner, r.paired, r.em, w.person
    from public.board_entries e
    join public.runs r on r.id = e.id
    join people w on w.player = e.player
    where e.board = p_board
  ),
  -- Each online run's host record with its guest's: the first guest to arrive that names no one else (and that the host
  -- names, when it names one).
  pairs as (
    select distinct on (h.run_id) h.id, g.player as partner, g.name as partner_name, g.verified as partner_verified,
           g."character" as partner_character, g.skin as partner_skin, g.person as partner_person,
           g.em as partner_em
    from visible h
    join visible g on g.run_id = h.run_id and g.paired and not g.pair_host and g.player <> h.player
    where h.paired and h.pair_host
      and (h.pair_partner is null or h.pair_partner = g.player::text)
      and (g.pair_partner is null or g.pair_partner = h.player::text)
    order by h.run_id, h.created_at, g.created_at
  ),
  pool as (
    select v.*, pr.partner, pr.partner_name, pr.partner_verified, pr.partner_character, pr.partner_skin, pr.partner_person,
           (v.em or coalesce(pr.partner_em, false)) as run_em
    from visible v
    left join pairs pr on pr.id = v.id
    cross join today t
    where (not v.paired or pr.id is not null)
      and (p_length is null or v.length = p_length)
      and (p_players is null or v.players = p_players)
      and (p_endless is null or v.endless = p_endless)
      and (p_character is null or v."character" = p_character or pr.partner_character = p_character)
      and (p_em is null or (v.em or coalesce(pr.partner_em, false)) = p_em)
      and case coalesce(p_period, 'all')
            when 'today' then coalesce(v.day, (v.created_at at time zone 'utc')::date) = t.d
            when 'week' then v.week = t.d - (extract(isodow from t.d)::integer - 1)
            else true
          end
  ),
  -- Each person's best run, played alone or in a pair.
  bests as (
    select distinct on (w.who) w.who, pool.id
    from pool
    cross join lateral (values (pool.person), (pool.partner_person)) as w(who)
    where w.who is not null
    order by w.who, pool.ranked desc, pool.arenas_cleared desc, pool.seconds asc, pool.created_at asc
  ),
  best as (
    select pool.* from pool where pool.id in (select bests.id from bests)
  ),
  ranked_rows as (
    select rank() over (order by b.ranked desc, b.arenas_cleared desc, b.seconds asc) as place,
           count(*) over () as entries,
           b.*
    from best b
  ),
  mine as (
    select min(r.place) as place, min(w.person::text)::uuid as person
    from people w left join ranked_rows r on r.person = w.person or r.partner_person = w.person
    where w.player = p_player
  )
  select r.place, r.entries, r.id, r.run_id,
         case when r.person = m.person and r.partner is distinct from p_player then p_player else r.player end,
         r.name, r.verified, r."character", r.skin, r.length, r.players,
         r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds, r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb), r.ascension, r.ranked,
         case when r.partner_person = m.person and r.person <> m.person then p_player else r.partner end,
         r.partner_name, r.partner_verified, r.partner_character, r.partner_skin, r.run_em
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or r.person = m.person
     or r.partner_person = m.person
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

revoke all on function public.board_view4(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer, boolean) from public;
grant execute on function public.board_view4(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer, boolean)
  to anon, authenticated;
