-- The boards by points, one place a person (2026-12-21, the user: "the leaderboards should be 1 by points ... we end up with
-- 3rd having 1M and 4th having 4M. 2, it should show best run so someone can't flood the leaderboards", "to show, of course we
-- keep them all"). Every run stays stored; only what the boards show changes, for every version of the game at once:
--
-- 1. The rows are ranked by the points they show, on every board (`ranked`: the total raised 10% an Ascension level; board_view,
--    for the versions before Ascension, by `total`). ENDLESS and CO-OP ranked by arenas cleared first, so a run of 1.67M over
--    52 arenas stood above one of 4.60M over 42. The games out there still send p_by_arenas: it stays a parameter and no longer
--    changes anything. Ties as before: more arenas, then the shorter time.
-- 2. A person has one place, their best run's, however many player ids they have (board_people): a reinstall, or a PC and a
--    Deck, made a second id with a second place. An online pair's row shows when it is the best run of either of the two, so
--    every row is somebody's best run and nobody's best is missing.
--
-- `player` is the asker's own id on a row of theirs posted under another of their ids, so every version still finds "YOU".

-- Who is the same person: the same Steam account; else the same name (any case) when its ids were used one after the other,
-- each joining after the last run of the ones before it, as a reinstall keeps the name and loses the id. Anyone can take any
-- name, so one whose ids played over the same time, or that two Steam accounts have, joins nobody: a stranger who takes a
-- player's name never takes their place while they play. The game's own first name (MERCENARY_ and four digits of the id) is
-- nobody's choice and joins nobody either. `person` is one of the person's own ids, never their Steam id.
--
-- It runs as the owner, since the public key can't read players.steam_id, and in a schema the API does not serve: which ids
-- share a Steam account is not for everyone to list. The boards' functions run as the asker, hence the grants. The desk reads
-- it through season-desk (runs_page), with the service key, by public.board_people.
create schema if not exists private;
revoke all on schema private from public;
grant usage on schema private to anon, authenticated, service_role;

create or replace function private.board_people() returns table (player uuid, person uuid)
language sql stable security definer set search_path = '' as $$
  with ids as (
    select p.id, lower(p.name) as name, p.steam_id, coalesce(p.steam_id, p.id::text) as unit, p.created_at,
           count(*) over (partition by lower(p.name)) as holders
    from public.players p
    where not p.blocked
  ),
  -- A name's holders: its Steam accounts and its unlinked ids, when each joined and last played.
  units as (
    select i.name, i.unit, max(i.steam_id) as steam_id, min(i.created_at) as joined, max(l.last_run) as last_run
    from ids i
    cross join lateral (select max(r.created_at) as last_run from public.runs r where r.player_id = i.id) l
    where i.holders > 1 and i.name !~ '^mercenary_[0-9a-f]{4}$'
    group by i.name, i.unit
  ),
  turns as (
    select u.name, u.joined > max(u.last_run) over (partition by u.name order by u.joined, u.unit
                                                    rows between unbounded preceding and 1 preceding) as in_turn
    from units u
    where u.last_run is not null
  ),
  one as (
    select u.name, max(u.steam_id) as steam_id
    from units u
    where not exists (select 1 from turns t where t.name = u.name and not t.in_turn)
    group by u.name
    having count(distinct u.steam_id) <= 1
  ),
  keyed as (
    select i.id, coalesce('s:' || i.steam_id, 's:' || o.steam_id, 'n:' || o.name, 'p:' || i.id::text) as key
    from ids i left join one o on o.name = i.name
  )
  select k.id, (min(k.id::text) over (partition by k.key))::uuid from keyed k;
$$;
revoke all on function private.board_people() from public;
grant execute on function private.board_people() to anon, authenticated, service_role;

create or replace function public.board_people(p_players uuid[]) returns table (player uuid, person uuid)
language sql stable security invoker set search_path = '' as $$
  select b.player, b.person from private.board_people() b where b.player = any(p_players);
$$;
revoke all on function public.board_people(uuid[]) from public, anon, authenticated;
grant execute on function public.board_people(uuid[]) to service_role;

-- 0.3.4h to 0.3.6e: by the total, which is what they show.
create or replace function public.board_view(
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
  people as (
    select b.player, b.person from private.board_people() b
  ),
  pool as (
    select e.*, r.run_id, r.receipt, w.person
    from public.board_entries e
    join public.runs r on r.id = e.id
    join people w on w.player = e.player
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
    select distinct on (pool.person) pool.*
    from pool
    order by pool.person, pool.total desc, pool.arenas_cleared desc, pool.seconds asc, pool.created_at asc
  ),
  ranked as (
    select rank() over (order by b.total desc, b.arenas_cleared desc, b.seconds asc) as place,
           count(*) over () as entries,
           b.*
    from best b
  ),
  mine as (
    select min(r.place) as place, min(w.person::text)::uuid as person
    from people w left join ranked r on r.person = w.person
    where w.player = p_player
  )
  select r.place, r.entries, r.id, r.run_id, case when r.person = m.person then p_player else r.player end, r.name, r.verified,
         r."character", r.skin, r.length, r.players, r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds,
         r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb)
  from ranked r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or r.person = m.person
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

-- 0.3.6f to 0.3.9j: by the raised score.
create or replace function public.board_view2(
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
  people as (
    select b.player, b.person from private.board_people() b
  ),
  pool as (
    select e.*, r.run_id, r.receipt, w.person
    from public.board_entries e
    join public.runs r on r.id = e.id
    join people w on w.player = e.player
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
    select distinct on (pool.person) pool.*
    from pool
    order by pool.person, pool.ranked desc, pool.arenas_cleared desc, pool.seconds asc, pool.created_at asc
  ),
  ranked_rows as (
    select rank() over (order by b.ranked desc, b.arenas_cleared desc, b.seconds asc) as place,
           count(*) over () as entries,
           b.*
    from best b
  ),
  mine as (
    select min(r.place) as place, min(w.person::text)::uuid as person
    from people w left join ranked_rows r on r.person = w.person
    where w.player = p_player
  )
  select r.place, r.entries, r.id, r.run_id, case when r.person = m.person then p_player else r.player end, r.name, r.verified,
         r."character", r.skin, r.length, r.players, r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds,
         r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb), r.ascension, r.ranked
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or r.person = m.person
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

-- After 0.3.9j: the same, an online pair's two records as one row (20261221120000_online_pairs.sql).
create or replace function public.board_view3(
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
  people as (
    select b.player, b.person from private.board_people() b
  ),
  visible as (
    select e.*, r.run_id, r.receipt, r.pair_host, r.pair_partner, r.paired, w.person
    from public.board_entries e
    join public.runs r on r.id = e.id
    join people w on w.player = e.player
    where e.board = p_board
  ),
  -- Each online run's host record with its guest's: the first guest to arrive that names no one else (and that the host
  -- names, when it names one).
  pairs as (
    select distinct on (h.run_id) h.id, g.player as partner, g.name as partner_name, g.verified as partner_verified,
           g."character" as partner_character, g.skin as partner_skin, g.person as partner_person
    from visible h
    join visible g on g.run_id = h.run_id and g.paired and not g.pair_host and g.player <> h.player
    where h.paired and h.pair_host
      and (h.pair_partner is null or h.pair_partner = g.player::text)
      and (g.pair_partner is null or g.pair_partner = h.player::text)
    order by h.run_id, h.created_at, g.created_at
  ),
  pool as (
    select v.*, pr.partner, pr.partner_name, pr.partner_verified, pr.partner_character, pr.partner_skin, pr.partner_person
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
         r.partner_name, r.partner_verified, r.partner_character, r.partner_skin
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or r.person = m.person
     or r.partner_person = m.person
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;
