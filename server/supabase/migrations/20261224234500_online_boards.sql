-- Online runs on boards of their own (2026-12-24, desk online-leaderboards, the "Online leaderboards" workshop
-- https://claude.ai/artifact/6nfPgj38P1dpLfbMhnbTUn; the user: "I don't see any online leadeboards, please fix", and their
-- picks: ONLINE second after DAILY with SPLIT SCREEN its own tab; a record whose partner's never comes shows at once with
-- the partner named, the two one row when the partner's arrives; one player in both seats counted, one row with the name
-- once; DAILY FOR TWO's own day board).
--
-- 1. `runs.coop_day`: DAILY FOR TWO's day, from the record's `coop_day` (the game sends it from the version after 0.4.0a on;
--    such a run still posts on the runs board as an online run, so BOUNTY, achievements and the season count it as before).
--    One a player a day, as the daily's: the game keeps one try a pair.
-- 2. board_view5: board_view4 with
--    - p_online (null every run; true online runs only, the ONLINE tab; false the rest, SPLIT SCREEN) and p_coop_day (any
--      date, the game sends its today: DAILY FOR TWO's runs only; TODAY is then the runs of that day's co-op daily, as
--      DAILY's, the day p_day);
--    - an online record whose partner's record is not there shows alone (pair_state 'lone'), its partner named from the
--      record when it names one; one row a run (the host's record when both sides' are lone); none while its partner's
--      record is held, hidden or its player blocked (a run's two records are held together). It is its own player's best
--      run only: the partner it names is not credited with it (a record could name anyone: the second read, 2026-12-25);
--    - one player in both seats (the record names its own player as the partner, or a pair's two ids, or a lone record's
--      and the one it names, are one person's) is one row with no partner (pair_state 'both');
--    - each row's `online` and `pair_state` ('pair', 'lone', 'both'; null for a run that was not online).
-- 3. board_view3 and board_view4 (0.3.9k to 0.4.0a) read board_view5 for every run, so the runs that hid there show on their
--    CO-OP tab too, with no update; a lone record there without its partner (they would draw "Chris & " for it).
alter table public.runs
  add column coop_day text generated always as (
    case when receipt ->> 'coop_day' ~ '^[0-9]{4}-[0-9]{2}-[0-9]{2}$' then receipt ->> 'coop_day' end
  ) stored;

create unique index runs_one_coop_daily on public.runs (player_id, coop_day) where coop_day is not null;

-- The online runs one of whose records is off the boards (hidden, held for a look, or its player blocked). It runs as the
-- owner, as board_people does: the public key sees neither hidden runs nor blocked players.
create or replace function private.withheld_runs() returns table (run_id text)
language sql stable security definer set search_path = '' as $$
  select distinct r.run_id
  from public.runs r
  join public.players p on p.id = r.player_id
  where r.paired and (r.hidden or p.blocked);
$$;
revoke all on function private.withheld_runs() from public;
grant execute on function private.withheld_runs() to anon, authenticated, service_role;

create or replace function public.board_view5(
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
  p_em boolean default null,
  p_online boolean default null,
  p_coop_day date default null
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
  em boolean,
  online boolean,
  pair_state text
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
  withheld as (
    select w.run_id from private.withheld_runs() w
  ),
  visible as (
    select e.*, r.run_id, r.receipt, r.pair_host, r.pair_partner, r.paired, r.em, r.coop_day, w.person
    from public.board_entries e
    join public.runs r on r.id = e.id
    join people w on w.player = e.player
    where e.board = p_board
      and (p_online is null or e.online = p_online)
      and (p_coop_day is null or r.coop_day is not null)
  ),
  -- Each online run's host record with its guest's: the first guest to arrive that names no one else (and that the host
  -- names, when it names one).
  pairs as (
    select distinct on (h.run_id) h.id, h.run_id, g.player as partner, g.name as partner_name, g.verified as partner_verified,
           g."character" as partner_character, g.skin as partner_skin, g.person as partner_person,
           g.em as partner_em
    from visible h
    join visible g on g.run_id = h.run_id and g.paired and not g.pair_host and g.player <> h.player
    where h.paired and h.pair_host
      and (h.pair_partner is null or h.pair_partner = g.player::text)
      and (g.pair_partner is null or g.pair_partner = h.player::text)
    order by h.run_id, h.created_at, g.created_at
  ),
  -- An online run with no pair on the board: one record of it (the host's, else the first to arrive), unless one of its
  -- records is off the boards.
  lone as (
    select distinct on (v.run_id) v.id
    from visible v
    where v.paired
      and not exists (select 1 from pairs p where p.run_id = v.run_id)
      and not exists (select 1 from withheld x where x.run_id = v.run_id)
    order by v.run_id, v.pair_host desc, v.created_at, v.id
  ),
  -- The partner a lone record names (a player on the boards, not the record's own).
  named as (
    select l.id, pl.id as partner, pl.name as partner_name, pl.verified as partner_verified, pw.person as partner_person
    from lone l
    join visible v on v.id = l.id
    join public.players pl on pl.id::text = v.pair_partner and pl.id <> v.player
    left join people pw on pw.player = pl.id
  ),
  pool as (
    select v.*,
           coalesce(pr.partner, nm.partner) as partner,
           coalesce(pr.partner_name, nm.partner_name) as partner_name,
           coalesce(pr.partner_verified, nm.partner_verified) as partner_verified,
           pr.partner_character, pr.partner_skin,
           pr.partner_person,
           (v.em or coalesce(pr.partner_em, false)) as run_em,
           case when not v.paired then null
                when v.pair_partner = v.player::text then 'both'
                when pr.id is not null and pr.partner_person = v.person then 'both'
                when nm.id is not null and nm.partner_person = v.person then 'both'
                when pr.id is not null then 'pair'
                else 'lone' end as pair_state
    from visible v
    left join pairs pr on pr.id = v.id
    left join named nm on nm.id = v.id
    cross join today t
    where (not v.paired or pr.id is not null or exists (select 1 from lone l where l.id = v.id))
      and (p_length is null or v.length = p_length)
      and (p_players is null or v.players = p_players)
      and (p_endless is null or v.endless = p_endless)
      and (p_character is null or v."character" = p_character or pr.partner_character = p_character)
      and (p_em is null or (v.em or coalesce(pr.partner_em, false)) = p_em)
      and case coalesce(p_period, 'all')
            -- coop_day compared as text: a record's day is only date-shaped ("2026-02-30" would stop a cast for everyone).
            when 'today' then case when v.day is not null then v.day = t.d
                                   when v.coop_day is not null then v.coop_day = to_char(t.d, 'YYYY-MM-DD')
                                   else (v.created_at at time zone 'utc')::date = t.d end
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
         case when r.person = m.person and (r.pair_state = 'both' or r.partner is distinct from p_player) then p_player
              else r.player end,
         r.name, r.verified, r."character", r.skin, r.length, r.players,
         r.endless, r.perks, r.total, r.arenas_cleared, r.arena_count, r.seconds, r.kills,
         coalesce((select sum(coalesce((a ->> 'hits')::bigint, 0)) from jsonb_array_elements(r.receipt -> 'arenas') a), 0)::bigint,
         r.completed, r.version, r.created_at, coalesce(r.receipt -> 'arenas', '[]'::jsonb), r.ascension, r.ranked,
         case when r.pair_state = 'both' then null
              when r.partner_person = m.person and r.person <> m.person then p_player
              else r.partner end,
         case when r.pair_state = 'both' then null else r.partner_name end,
         case when r.pair_state = 'both' then null else r.partner_verified end,
         case when r.pair_state = 'both' then null else r.partner_character end,
         case when r.pair_state = 'both' then null else r.partner_skin end,
         r.run_em, r.online, r.pair_state
  from ranked_rows r
  cross join mine m
  where r.place <= greatest(1, least(coalesce(p_limit, 10), 100))
     or r.person = m.person
     or r.partner_person = m.person
     or (m.place is not null and abs(r.place - m.place) <= greatest(0, least(coalesce(p_around, 0), 10)))
  order by r.place, r.created_at;
$$;

revoke all on function public.board_view5(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer, boolean,
  boolean, date) from public;
grant execute on function public.board_view5(text, text, date, text, smallint, boolean, boolean, text, uuid, integer, integer, boolean,
  boolean, date) to anon, authenticated;

-- 0.4.0 and 0.4.0a: every run, as board_view5 gives it.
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
  select v.place, v.entries, v.run, v.run_id, v.player, v.name, v.verified, v."character", v.skin, v.length, v.players, v.endless,
         v.perks, v.total, v.arenas_cleared, v.arena_count, v.seconds, v.kills, v.hits, v.completed, v.version, v.created_at,
         v.arenas, v.ascension, v.ranked,
         case when v.pair_state = 'lone' then null else v.partner end,
         case when v.pair_state = 'lone' then null else v.partner_name end,
         case when v.pair_state = 'lone' then null else v.partner_verified end,
         v.partner_character, v.partner_skin, v.em
  from public.board_view5(p_board, p_period, p_day, p_length, p_players, p_endless, p_by_arenas, p_character, p_player, p_limit,
                          p_around, p_em, null, null) v;
$$;

-- 0.3.9k to 0.3.9p: every run, both Enhanced Movement sides.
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
  select v.place, v.entries, v.run, v.run_id, v.player, v.name, v.verified, v."character", v.skin, v.length, v.players, v.endless,
         v.perks, v.total, v.arenas_cleared, v.arena_count, v.seconds, v.kills, v.hits, v.completed, v.version, v.created_at,
         v.arenas, v.ascension, v.ranked,
         case when v.pair_state = 'lone' then null else v.partner end,
         case when v.pair_state = 'lone' then null else v.partner_name end,
         case when v.pair_state = 'lone' then null else v.partner_verified end,
         v.partner_character, v.partner_skin
  from public.board_view5(p_board, p_period, p_day, p_length, p_players, p_endless, p_by_arenas, p_character, p_player, p_limit,
                          p_around, null, null, null) v;
$$;
