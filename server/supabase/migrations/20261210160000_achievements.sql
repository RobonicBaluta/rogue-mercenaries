-- Achievements on the boards' server (server/supabase/SEASON.md "Achievements"; the user's answers on the Achievements
-- workshop, 2026-12-10, https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z, desk card achievements). The PC counts CAREER,
-- FEATS, SECRETS and CHARACTERS and sends what it has with each season state ask (ach_claims: id and tier, with the
-- points they are worth); the server checks LADDER and its SECRET itself (ach_awards: one row each time one is earned,
-- ach_earned: how many times) and the holiday events' missions (event_done; their BOUNTY in the ledger as kind 'event';
-- the event's title and badge owned via 'event', an achievement's via 'achievement'). ach_checked remembers which closed
-- day and season were worked out (once each), ach_day_top each day's daily top 100 (the streak), ach_settings the
-- developer's player id ("Beat the Developer"). Only the functions' secret key reads or writes them and calls ach_rarity;
-- the public reads are season_board's new kind 'achievements' (points, best first) and season_profile's new points:
-- both count the server-checked ones alone (ach_earned; the workshop: "the board can only count the server-checked ones").
-- The PC's claims count for rarity and the player's own total (the season state's answer), never for others.

alter table public.ledger drop constraint if exists ledger_kind_check;
alter table public.ledger add constraint ledger_kind_check
  check (kind in ('run', 'daily_bonus', 'online_bonus', 'contract', 'purchase', 'adjust', 'event'));
alter table public.owned drop constraint if exists owned_via_check;
alter table public.owned add constraint owned_via_check check (via in ('buy', 'gift', 'set', 'achievement', 'event'));

create table public.ach_claims (
  wallet text not null,
  id text not null,
  tier integer not null check (tier >= 1),
  points integer not null check (points >= 0),
  updated_at timestamptz not null default now(),
  primary key (wallet, id)
);

create table public.ach_earned (
  wallet text not null,
  id text not null,
  times integer not null default 1 check (times >= 1),
  points integer not null check (points >= 0),
  first_at timestamptz not null default now(),
  last_at timestamptz not null default now(),
  primary key (wallet, id)
);

-- ref: the day (a daily's place, the streak), season:<id>, run:<id> or once.
create table public.ach_awards (
  wallet text not null,
  id text not null,
  ref text not null,
  at timestamptz not null default now(),
  primary key (wallet, id, ref)
);

create table public.ach_checked (
  what text primary key,  -- day:<date>, season:<id>
  at timestamptz not null default now()
);

create table public.ach_day_top (
  day date not null,
  wallet text not null,
  primary key (day, wallet)
);
create index ach_day_top_wallet on public.ach_day_top (wallet, day);

create table public.ach_settings (
  key text primary key,  -- developer: the developer's players.id
  value text not null
);

create table public.event_done (
  wallet text not null,
  mission text not null,
  at timestamptz not null default now(),
  primary key (wallet, mission)
);

alter table public.ach_claims enable row level security;
alter table public.ach_earned enable row level security;
alter table public.ach_awards enable row level security;
alter table public.ach_checked enable row level security;
alter table public.ach_day_top enable row level security;
alter table public.ach_settings enable row level security;
alter table public.event_done enable row level security;
revoke all on public.ach_claims, public.ach_earned, public.ach_awards, public.ach_checked, public.ach_day_top,
  public.ach_settings, public.event_done from anon, authenticated;

-- How many wallets have each achievement, and how many wallets have any (the "EARNED BY 4%" line).
create function public.ach_rarity() returns table (id text, n bigint, players bigint)
language sql stable security definer set search_path = public as $$
  with every as (
    select c.wallet, c.id from public.ach_claims c
    union
    select e.wallet, e.id from public.ach_earned e
  ),
  people as (select count(distinct e.wallet) as n from every e)
  select e.id, count(*)::bigint, (select people.n from people)::bigint
  from every e
  group by e.id;
$$;

-- season_board with a third kind, 'achievements': wallets by their server-checked points (ach_earned). The same rows.
create or replace function public.season_board(p_kind text default 'season', p_player uuid default null, p_limit integer default 20)
returns table (place integer, player uuid, name text, amount bigint, mine boolean)
language sql stable security definer set search_path = public as $$
  with cur as (select s.id from public.season_current() s),
  sums as (
    select l.wallet, sum(l.amount)::bigint as amount
    from public.ledger l
    where p_kind in ('season', 'lifetime') and l.status = 'paid' and l.kind <> 'purchase'
      and (p_kind = 'lifetime' or l.season = (select cur.id from cur))
    group by l.wallet
    having sum(l.amount) > 0
    union all
    select e.wallet, sum(e.points)::bigint
    from public.ach_earned e
    where p_kind = 'achievements'
    group by e.wallet
    having sum(e.points) > 0
  ),
  shown as (
    select s.wallet, s.amount, f.player, f.name
    from sums s
    cross join lateral public.season_wallet_face(s.wallet) f
    where not f.blocked
  ),
  ranked as (
    select (rank() over (order by sh.amount desc))::integer as place, sh.*
    from shown sh
  ),
  me as (select public.season_wallet_of(p_player) as wallet)
  select r.place, r.player, r.name, r.amount, (r.wallet = me.wallet) is true
  from ranked r
  cross join me
  where r.place <= greatest(1, least(coalesce(p_limit, 20), 100)) or r.wallet = me.wallet
  order by r.place, r.name;
$$;

-- season_profile with the wallet's server-checked achievement points last (the profile card's ACHIEVEMENTS line, seen by
-- others). Its row changes, so it is made again (the same body, its grants again).
drop function public.season_profile(uuid);
create function public.season_profile(p_player uuid)
returns table (name text, tag_shown boolean, lifetime bigint, earned bigint, seasons jsonb, tier text, runs integer,
               since timestamptz, points bigint)
language sql stable security definer set search_path = public as $$
  with me as (
    select p.name, public.season_wallet_of(p.id) as wallet
    from public.players p
    where p.id = p_player and not p.blocked
  ),
  cur as (select s.id from public.season_current() s),
  per as (
    select s.id, s.name, s.year,
           coalesce((select sum(l.amount) from public.ledger l, me
                     where l.wallet = me.wallet and l.season = s.id and l.status = 'paid' and l.kind <> 'purchase'), 0)::bigint
             as earned,
           exists (select 1 from public.owned o join public.catalogue c on c.item = o.item, me
                   where o.wallet = me.wallet and o.season = s.id and c.kind = 'set' and not o.wiped) as summit
    from public.seasons s
  )
  select me.name,
         false,
         t.lifetime,
         t.earned,
         coalesce((select jsonb_agg(jsonb_build_object('id', per.id, 'name', per.name, 'year', per.year,
                                                        'earned', per.earned, 'summit', per.summit) order by per.id)
                   from per where per.earned > 0 or per.summit), '[]'::jsonb),
         public.season_tier_for(public.season_eur(me.wallet)),
         (select count(*) from public.runs r
          where r.player_id in (select public.season_wallet_players(me.wallet)) and not r.hidden)::integer,
         (select min(p.created_at) from public.players p where p.id in (select public.season_wallet_players(me.wallet))),
         coalesce((select sum(e.points) from public.ach_earned e where e.wallet = me.wallet), 0)::bigint
  from me
  left join cur on true
  cross join lateral public.season_totals(me.wallet, cur.id) t;
$$;
revoke all on function public.season_profile(uuid) from public, anon, authenticated;
grant execute on function public.season_profile(uuid) to anon, authenticated, service_role;

revoke all on function public.ach_rarity() from public, anon, authenticated;
grant execute on function public.ach_rarity() to service_role;

-- A Steam link (season_link sets players.steam_id, then moves the ledger, items and look) moves the holding wallet's
-- achievements with them: each claim at the higher tier, each award once (the times counted again from them), the daily
-- tops (the streak) and the event's missions done (their BOUNTY moved with the ledger, so never paid twice).
create or replace function public.ach_follow_link() returns trigger
language plpgsql security definer set search_path = public as $$
declare
  v_from text := 'p:' || new.id::text;
  v_to text := 's:' || new.steam_id;
begin
  insert into public.ach_claims (wallet, id, tier, points, updated_at)
  select v_to, c.id, c.tier, c.points, c.updated_at from public.ach_claims c where c.wallet = v_from
  on conflict (wallet, id) do update set tier = greatest(public.ach_claims.tier, excluded.tier),
    points = greatest(public.ach_claims.points, excluded.points),
    updated_at = greatest(public.ach_claims.updated_at, excluded.updated_at);
  delete from public.ach_claims where wallet = v_from;
  insert into public.ach_awards (wallet, id, ref, at)
  select v_to, a.id, a.ref, a.at from public.ach_awards a where a.wallet = v_from
  on conflict (wallet, id, ref) do nothing;
  delete from public.ach_awards where wallet = v_from;
  insert into public.ach_earned (wallet, id, times, points, first_at, last_at)
  select v_to, e.id, e.times, e.points, e.first_at, e.last_at from public.ach_earned e where e.wallet = v_from
  on conflict (wallet, id) do update set times = greatest(public.ach_earned.times, excluded.times),
    first_at = least(public.ach_earned.first_at, excluded.first_at),
    last_at = greatest(public.ach_earned.last_at, excluded.last_at);
  update public.ach_earned e
  set times = greatest(e.times, (select count(*)::integer from public.ach_awards a where a.wallet = v_to and a.id = e.id))
  where e.wallet = v_to;
  delete from public.ach_earned where wallet = v_from;
  insert into public.ach_day_top (day, wallet)
  select d.day, v_to from public.ach_day_top d where d.wallet = v_from
  on conflict (day, wallet) do nothing;
  delete from public.ach_day_top where wallet = v_from;
  insert into public.event_done (wallet, mission, at)
  select v_to, m.mission, m.at from public.event_done m where m.wallet = v_from
  on conflict (wallet, mission) do nothing;
  delete from public.event_done where wallet = v_from;
  return new;
end;
$$;
revoke all on function public.ach_follow_link() from public, anon, authenticated;
drop trigger if exists ach_follow_link on public.players;
create trigger ach_follow_link after update of steam_id on public.players
for each row when (old.steam_id is null and new.steam_id is not null) execute function public.ach_follow_link();

-- season_start as 20261210140000 made it, and the first season's test time's achievements go with its items (their titles
-- and badges are its items, deleted above them): the awards, the times, the daily tops and the event's missions done. The
-- PC's claims stay (each PC sends them again), and so do the days and seasons already worked out (never awarded again).
create or replace function public.season_start(p_id integer, p_at timestamptz) returns jsonb
language plpgsql set search_path = public as $$
declare
  s public.seasons;
  n_ledger integer;
  n_owned integer;
  n_ach integer := 0;
begin
  select * into s from public.seasons where id = p_id for update;
  if not found then raise exception 'no season %', p_id; end if;
  if not s.test then raise exception 'season % is not a test season (started already)', p_id; end if;
  if p_at is null or p_at >= s.ends_at then raise exception 'season % would start after its end', p_id; end if;
  delete from public.ledger where season = p_id;
  get diagnostics n_ledger = row_count;
  update public.looks k set
    plate = case when k.plate in (select c.item from public.catalogue c where c.season = p_id) then null else k.plate end,
    title = case when k.title in (select c.item from public.catalogue c where c.season = p_id) then null else k.title end,
    badge = case when k.badge in (select c.item from public.catalogue c where c.season = p_id) then null else k.badge end,
    colour = case when k.colour in (select c.item from public.catalogue c where c.season = p_id) then null else k.colour end,
    updated_at = now();
  delete from public.owned where season = p_id;
  get diagnostics n_owned = row_count;
  delete from public.wiped_runs where season = p_id;
  if p_id = (select min(x.id) from public.seasons x) then
    delete from public.ach_awards;
    delete from public.ach_earned;
    get diagnostics n_ach = row_count;
    delete from public.ach_day_top;
    delete from public.event_done;
  end if;
  update public.seasons set starts_at = p_at, test = false where id = p_id;
  return jsonb_build_object('season', p_id, 'starts_at', p_at, 'ledger_deleted', n_ledger, 'owned_deleted', n_owned,
                            'achievements_deleted', n_ach);
end;
$$;
revoke all on function public.season_start(integer, timestamptz) from public, anon, authenticated;
