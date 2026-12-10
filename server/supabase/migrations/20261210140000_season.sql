-- The Season Shop (server/supabase/SEASON.md; the user's Season Shop and VIP workshop, desk card online-shop, 2026-12-10,
-- https://claude.ai/artifact/RkMDGXrCAe7ELgMxb55ebY): BOUNTY paid for accepted runs into a wallet (one a Steam account, or
-- an install's holding wallet before it links), weekly contracts, a seasonal shop of looks, gifts, Ko-fi supporters' tiers
-- and the Discord bot's claims. The seasons, tiers and catalogue rows come from configs/season.json through
-- scripts/season_sync.py (migration 20261210150000_season_catalogue.sql, applied after this one).
--
-- Only the functions' secret key reads or writes the new tables (row-level security on, no policies, anon and
-- authenticated revoked); the public reads are the security definer RPCs at the end (season_looks, season_board,
-- season_profile, season_supporters). Postgres 15 or newer.

-- A version pays BOUNTY only when the release that ships the shop says so.
alter table public.versions add column bounty boolean not null default false;

-- The tag a supporter writes in the Ko-fi message (RM- and 5 Crockford base32 characters), given on the first state call.
-- A PC and a Deck share one Steam account, so steam_id is no longer unique.
alter table public.players add column tag text unique check (tag ~ '^RM-[0-9A-HJKMNP-TV-Z]{5}$');
alter table public.players drop constraint if exists players_steam_id_key;
create index if not exists players_steam_id on public.players (steam_id) where steam_id is not null;

create table public.seasons (
  id integer primary key,
  name text not null,
  year integer not null,
  starts_at timestamptz not null,
  ends_at timestamptz not null,
  test boolean not null default true,  -- the closed beta's: season_start clears it and its rows
  check (ends_at > starts_at)
);

-- The supporters' ladder (configs/season.json tiers): a wallet's tier is the highest one its assigned payments reach.
create table public.season_tiers (
  id text primary key,
  name text not null,
  eur numeric(10, 2) not null unique check (eur > 0),
  sort integer not null default 0
);

create table public.catalogue (
  item text primary key,
  season integer not null references public.seasons (id),
  kind text not null check (kind in ('plate', 'title', 'badge', 'colour', 'album', 'set')),
  name text not null,
  price bigint check (price > 0),           -- null for hidden items (given by a set)
  grants text[] not null default '{}',      -- a set's hidden items
  hidden boolean not null default false,
  sort integer not null default 0,
  check (hidden = (price is null))
);

-- Every BOUNTY movement. ref: run:<runs.id> (a run's pay, its bonuses in the same amount; note says which),
-- contract:<week>:<slot>:<wallet>, buy:<wallet>:<item>, gift:<from>:<to>:<item>, adjust:<uuid>.
create table public.ledger (
  id bigserial primary key,
  wallet text not null check (wallet ~ '^(s:[0-9]{17}|p:[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})$'),
  player uuid references public.players (id) on delete set null,
  season integer not null references public.seasons (id),
  kind text not null check (kind in ('run', 'daily_bonus', 'online_bonus', 'contract', 'purchase', 'adjust')),
  amount bigint not null,
  points bigint not null default 0,
  ref text not null unique,
  run bigint references public.runs (id) on delete set null,
  status text not null check (status in ('paid', 'held', 'refused', 'wiped')),
  was text check (was in ('paid', 'held', 'refused')),  -- the status a wipe replaced
  note text,
  created_at timestamptz not null default now(),
  decided_at timestamptz
);
create index ledger_wallet_season on public.ledger (wallet, season);
create index ledger_wallet_time on public.ledger (wallet, created_at);
create index ledger_held on public.ledger (created_at) where status = 'held';
create index ledger_run on public.ledger (run) where run is not null;

create table public.owned (
  wallet text not null,
  item text not null references public.catalogue (item),
  season integer not null references public.seasons (id),
  via text not null check (via in ('buy', 'gift', 'set')),
  from_wallet text,
  at timestamptz not null default now(),
  wiped boolean not null default false,
  primary key (wallet, item)
);
create index owned_season on public.owned (season);

create table public.looks (
  wallet text primary key,
  plate text,
  title text,
  badge text,
  colour text,
  updated_at timestamptz not null default now()
);

-- Ko-fi's payments (kofi_transaction_id is the id). raw is Ko-fi's JSON without the email, the verification token or a
-- shop order's shipping address.
create table public.payments (
  id text primary key,
  at timestamptz not null,
  amount numeric(10, 2) not null check (amount >= 0),
  currency text not null default '',
  kind text not null default '',
  monthly boolean not null default false,
  from_name text not null default '',
  public boolean not null default false,
  message text not null default '',
  tag text,
  wallet text,
  status text not null check (status in ('assigned', 'unassigned', 'refunded', 'ignored')),
  raw jsonb not null default '{}'::jsonb,
  decided_at timestamptz
);
create index payments_wallet on public.payments (wallet) where wallet is not null;
create index payments_at on public.payments (at desc);

-- The Discord bot's /supporter claims: one tag a Discord user.
create table public.discord_links (
  tag text primary key references public.players (tag) on update cascade on delete cascade,
  discord_user text not null unique,
  at timestamptz not null default now()
);

-- The runs a wipe hid, so its undo shows exactly those again (and never one moderation had hidden before).
create table public.wiped_runs (
  wallet text not null,
  run bigint not null references public.runs (id) on delete cascade,
  season integer not null references public.seasons (id),
  at timestamptz not null default now(),
  primary key (wallet, run)
);

alter table public.seasons enable row level security;
alter table public.season_tiers enable row level security;
alter table public.catalogue enable row level security;
alter table public.ledger enable row level security;
alter table public.owned enable row level security;
alter table public.looks enable row level security;
alter table public.payments enable row level security;
alter table public.discord_links enable row level security;
alter table public.wiped_runs enable row level security;
revoke all on public.seasons, public.season_tiers, public.catalogue, public.ledger, public.owned, public.looks,
  public.payments, public.discord_links, public.wiped_runs from anon, authenticated;
revoke all on sequence public.ledger_id_seq from anon, authenticated;

-- ---- Helpers (the functions' secret key only) -------------------------------------------------------------------------

-- A player's wallet: s:<steamid64> once linked, else p:<players.id> (the install's holding wallet).
create function public.season_wallet_of(p_player uuid) returns text
language sql stable set search_path = public as $$
  select case when p.steam_id is not null then 's:' || p.steam_id else 'p:' || p.id::text end
  from public.players p
  where p.id = p_player;
$$;

-- The player rows behind a wallet: every install linked to that Steam account, or the one unlinked install.
create function public.season_wallet_players(p_wallet text) returns setof uuid
language sql stable set search_path = public as $$
  select p.id from public.players p
  where left(p_wallet, 2) = 's:' and p.steam_id = substr(p_wallet, 3)
  union all
  select p.id from public.players p
  where left(p_wallet, 2) = 'p:' and p.steam_id is null and p.id::text = substr(p_wallet, 3);
$$;

-- The current season: starts_at <= now() < ends_at (the latest start if two overlap).
create function public.season_current() returns setof public.seasons
language sql stable rows 1 set search_path = public as $$
  select s.* from public.seasons s
  where s.starts_at <= now() and now() < s.ends_at
  order by s.starts_at desc
  limit 1;
$$;

-- A wallet's sums: balance (the season's paid rows, purchases negative), earned (the season's paid run, bonus, contract
-- and adjust rows), lifetime (every season's earned), held (the season's rows waiting for review), today and
-- today_points (the run rows of that UTC day, paid or held: the day's limit and the review's day).
create function public.season_totals(p_wallet text, p_season integer, p_day date default null)
returns table (balance bigint, earned bigint, lifetime bigint, held bigint, today bigint, today_points bigint)
language sql stable set search_path = public as $$
  with d as (
    select (coalesce(p_day, (now() at time zone 'utc')::date)::timestamp at time zone 'utc') as t0
  )
  select
    coalesce(sum(l.amount) filter (where l.season = p_season and l.status = 'paid'), 0)::bigint,
    coalesce(sum(l.amount) filter (where l.season = p_season and l.status = 'paid' and l.kind <> 'purchase'), 0)::bigint,
    coalesce(sum(l.amount) filter (where l.status = 'paid' and l.kind <> 'purchase'), 0)::bigint,
    coalesce(sum(l.amount) filter (where l.season = p_season and l.status = 'held'), 0)::bigint,
    coalesce(sum(l.amount) filter (where l.kind = 'run' and l.status in ('paid', 'held')
                                     and l.created_at >= d.t0 and l.created_at < d.t0 + interval '1 day'), 0)::bigint,
    coalesce(sum(l.points) filter (where l.kind = 'run' and l.status in ('paid', 'held')
                                     and l.created_at >= d.t0 and l.created_at < d.t0 + interval '1 day'), 0)::bigint
  from d
  left join public.ledger l on l.wallet = p_wallet
  group by d.t0;
$$;

-- A wallet's supporter money: its assigned payments (another currency counts as its number).
create function public.season_eur(p_wallet text) returns numeric
language sql stable set search_path = public as $$
  select coalesce(sum(pay.amount), 0) from public.payments pay where pay.wallet = p_wallet and pay.status = 'assigned';
$$;

-- The highest tier an amount reaches, or null.
create function public.season_tier_for(p_eur numeric) returns text
language sql stable set search_path = public as $$
  select t.id from public.season_tiers t where t.eur <= coalesce(p_eur, 0) order by t.eur desc limit 1;
$$;

-- The player row a wallet is shown by: its most recently updated one.
create function public.season_wallet_face(p_wallet text) returns table (player uuid, name text, blocked boolean)
language sql stable set search_path = public as $$
  select p.id, p.name,
         exists (select 1 from public.players b where b.id in (select public.season_wallet_players(p_wallet)) and b.blocked)
  from public.players p
  where p.id in (select public.season_wallet_players(p_wallet))
  order by p.updated_at desc, p.id
  limit 1;
$$;

-- A look's slot as shown: the item only while the wallet owns it and it is not wiped.
create function public.season_shown(p_wallet text, p_item text) returns text
language sql stable set search_path = public as $$
  select o.item from public.owned o where o.wallet = p_wallet and o.item = p_item and not o.wiped;
$$;

-- Buying from the shop, atomically (a lock on the wallet: two buys never spend the same BOUNTY). Answers {code, balance}:
-- code ok, no_item, not_on_sale, owned or poor. A set gives its grants too (via set).
create function public.season_buy(p_wallet text, p_player uuid, p_item text, p_season integer) returns jsonb
language plpgsql set search_path = public as $$
declare
  c public.catalogue;
  bal bigint;
begin
  perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || p_wallet, 0));
  select * into c from public.catalogue where item = p_item;
  if not found then return jsonb_build_object('code', 'no_item'); end if;
  select t.balance into bal from public.season_totals(p_wallet, p_season) t;
  if c.hidden or c.price is null or c.season <> p_season then
    return jsonb_build_object('code', 'not_on_sale', 'balance', bal);
  end if;
  if exists (select 1 from public.owned o where o.wallet = p_wallet and o.item = p_item) then
    return jsonb_build_object('code', 'owned', 'balance', bal);
  end if;
  if bal < c.price then return jsonb_build_object('code', 'poor', 'balance', bal); end if;
  insert into public.ledger (wallet, player, season, kind, amount, ref, status, note)
  values (p_wallet, p_player, p_season, 'purchase', -c.price, 'buy:' || p_wallet || ':' || p_item, 'paid', c.name);
  insert into public.owned (wallet, item, season, via) values (p_wallet, p_item, c.season, 'buy');
  insert into public.owned (wallet, item, season, via)
  select p_wallet, g.item, c.season, 'set' from unnest(c.grants) as g(item)
  on conflict (wallet, item) do nothing;
  return jsonb_build_object('code', 'ok', 'balance', bal - c.price);
end;
$$;

-- A gift, atomically (both wallets locked, in order). Answers {code, balance}: ok, no_item, set, self, not_on_sale, owned,
-- limit (p_per_day gifts this UTC day) or poor.
create function public.season_gift(p_from text, p_player uuid, p_to text, p_item text, p_season integer, p_per_day integer)
returns jsonb
language plpgsql set search_path = public as $$
declare
  c public.catalogue;
  bal bigint;
  given integer;
  t0 timestamptz := ((now() at time zone 'utc')::date)::timestamp at time zone 'utc';
begin
  perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || least(p_from, p_to), 0));
  perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || greatest(p_from, p_to), 0));
  select * into c from public.catalogue where item = p_item;
  if not found then return jsonb_build_object('code', 'no_item'); end if;
  select t.balance into bal from public.season_totals(p_from, p_season) t;
  if c.kind = 'set' then return jsonb_build_object('code', 'set', 'balance', bal); end if;
  if p_from = p_to then return jsonb_build_object('code', 'self', 'balance', bal); end if;
  if c.hidden or c.price is null or c.season <> p_season then
    return jsonb_build_object('code', 'not_on_sale', 'balance', bal);
  end if;
  if exists (select 1 from public.owned o where o.wallet = p_to and o.item = p_item) then
    return jsonb_build_object('code', 'owned', 'balance', bal);
  end if;
  select count(*) into given from public.ledger l
  where l.wallet = p_from and l.kind = 'purchase' and starts_with(l.ref, 'gift:' || p_from || ':')
    and l.status <> 'refused' and l.created_at >= t0 and l.created_at < t0 + interval '1 day';
  if given >= p_per_day then return jsonb_build_object('code', 'limit', 'balance', bal); end if;
  if bal < c.price then return jsonb_build_object('code', 'poor', 'balance', bal); end if;
  insert into public.ledger (wallet, player, season, kind, amount, ref, status, note)
  values (p_from, p_player, p_season, 'purchase', -c.price, 'gift:' || p_from || ':' || p_to || ':' || p_item, 'paid',
          'gift: ' || c.name);
  insert into public.owned (wallet, item, season, via, from_wallet) values (p_to, p_item, c.season, 'gift', p_from);
  return jsonb_build_object('code', 'ok', 'balance', bal - c.price);
end;
$$;

-- Linking a player to Steam, atomically: sets players.steam_id and moves the holding wallet p:<id> into s:<steam> (its
-- ledger rows, items, look and payments; a look already on the Steam wallet wins, an item both own stays the Steam
-- wallet's), then deletes the player's link codes. Answers {code, wallet, moved}: ok, no_player, bad_steam, or other
-- (the player is linked to another Steam account already).
create function public.season_link(p_player uuid, p_steam text) returns jsonb
language plpgsql set search_path = public as $$
declare
  cur text;
  v_from text := 'p:' || p_player::text;
  v_to text := 's:' || p_steam;
  moved integer := 0;
begin
  if p_steam is null or p_steam !~ '^[0-9]{17}$' then return jsonb_build_object('code', 'bad_steam'); end if;
  select p.steam_id into cur from public.players p where p.id = p_player for update;
  if not found then return jsonb_build_object('code', 'no_player'); end if;
  if cur is not null and cur <> p_steam then return jsonb_build_object('code', 'other', 'wallet', 's:' || cur); end if;
  if cur is null then
    perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || least(v_from, v_to), 0));
    perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || greatest(v_from, v_to), 0));
    update public.players set steam_id = p_steam, updated_at = now() where id = p_player;
    update public.ledger set wallet = v_to where wallet = v_from;
    get diagnostics moved = row_count;
    -- A contract the holding wallet met counts as the Steam wallet's (it is not paid twice), unless both met it.
    update public.ledger l set ref = left(l.ref, length(l.ref) - length(v_from)) || v_to
    where l.wallet = v_to and l.kind = 'contract' and right(l.ref, length(v_from) + 1) = ':' || v_from
      and not exists (select 1 from public.ledger x where x.ref = left(l.ref, length(l.ref) - length(v_from)) || v_to);
    delete from public.owned o
    where o.wallet = v_from and exists (select 1 from public.owned t where t.wallet = v_to and t.item = o.item);
    update public.owned set wallet = v_to where wallet = v_from;
    update public.owned set from_wallet = v_to where from_wallet = v_from;
    insert into public.looks (wallet, plate, title, badge, colour, updated_at)
    select v_to, k.plate, k.title, k.badge, k.colour, now() from public.looks k where k.wallet = v_from
    on conflict (wallet) do nothing;
    delete from public.looks where wallet = v_from;
    update public.payments set wallet = v_to where wallet = v_from;
    update public.wiped_runs set wallet = v_to where wallet = v_from;
  end if;
  delete from public.link_codes where player_id = p_player;
  return jsonb_build_object('code', 'ok', 'wallet', v_to, 'moved', moved);
end;
$$;

-- The desk's wipe of a wallet (or its undo) in the current season: its ledger rows become wiped (was keeps the status),
-- its items wiped, its players' runs of the season hidden (wiped_runs remembers which); undo puts each back. Answers the
-- ledger rows changed.
create function public.season_wipe(p_wallet text, p_undo boolean) returns integer
language plpgsql set search_path = public as $$
declare
  s public.seasons;
  n integer := 0;
begin
  select * into s from public.season_current();
  if s.id is null then return 0; end if;
  perform pg_advisory_xact_lock(hashtextextended('season-wallet:' || p_wallet, 0));
  if not coalesce(p_undo, false) then
    update public.ledger set was = status, status = 'wiped', decided_at = now()
    where wallet = p_wallet and season = s.id and status <> 'wiped';
    get diagnostics n = row_count;
    update public.owned set wiped = true where wallet = p_wallet and season = s.id and not wiped;
    insert into public.wiped_runs (wallet, run, season)
    select p_wallet, r.id, s.id from public.runs r
    where r.player_id in (select public.season_wallet_players(p_wallet))
      and r.created_at >= s.starts_at and r.created_at < s.ends_at and not r.hidden
    on conflict (wallet, run) do nothing;
    update public.runs set hidden = true
    where id in (select w.run from public.wiped_runs w where w.wallet = p_wallet and w.season = s.id);
  else
    update public.ledger set status = coalesce(was, 'paid'), was = null, decided_at = now()
    where wallet = p_wallet and season = s.id and status = 'wiped';
    get diagnostics n = row_count;
    update public.owned set wiped = false where wallet = p_wallet and season = s.id and wiped;
    update public.runs set hidden = false
    where id in (select w.run from public.wiped_runs w where w.wallet = p_wallet and w.season = s.id);
    delete from public.wiped_runs where wallet = p_wallet and season = s.id;
  end if;
  return n;
end;
$$;

-- The release that ships a test season starts it: its ledger rows (contracts included), items, the looks of its items and
-- its wipes' records go; starts_at = p_at; test cleared. Only a test season (a started one is refused, so a stray call
-- never empties a real season). Run by hand: select public.season_start(1, now()).
create function public.season_start(p_id integer, p_at timestamptz) returns jsonb
language plpgsql set search_path = public as $$
declare
  s public.seasons;
  n_ledger integer;
  n_owned integer;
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
  update public.seasons set starts_at = p_at, test = false where id = p_id;
  return jsonb_build_object('season', p_id, 'starts_at', p_at, 'ledger_deleted', n_ledger, 'owned_deleted', n_owned);
end;
$$;

-- ---- The desk's reads (the functions' secret key only) ----------------------------------------------------------------

create function public.season_desk_queue()
returns table (id bigint, wallet text, player uuid, name text, board text, total bigint, ranked bigint, points bigint,
               amount bigint, "character" text, length text, online boolean, arenas_cleared integer, kills bigint,
               seconds double precision, version text, created_at timestamptz, receipt jsonb)
language sql stable set search_path = public as $$
  select l.id, l.wallet, l.player, p.name, r.board, r.total, r.ranked, l.points, l.amount, r."character", r.length,
         r.online, r.arenas_cleared, r.kills, r.seconds, r.version, l.created_at, r.receipt
  from public.ledger l
  left join public.runs r on r.id = l.run
  left join public.players p on p.id = l.player
  where l.status = 'held'
  order by l.created_at, l.id
  limit 500;
$$;

-- Wallets by a player's name or tag (case ignored, part of it is enough), at most 30.
create function public.season_desk_players(p_q text)
returns table (wallet text, names text[], tags text[], steam_id text, balance bigint, earned bigint, lifetime bigint,
               held bigint, tier text, blocked boolean, wiped boolean)
language sql stable set search_path = public as $$
  with q as (
    select '%' || replace(replace(replace(coalesce(trim(p_q), ''), '\', '\\'), '%', '\%'), '_', '\_') || '%' as pat
  ),
  hits as (
    select public.season_wallet_of(p.id) as wallet, max(p.updated_at) as seen
    from public.players p, q
    where p.name ilike q.pat or coalesce(p.tag, '') ilike q.pat
    group by 1
    order by seen desc
    limit 30
  ),
  cur as (select s.id from public.season_current() s)
  select h.wallet,
         array(select p.name from public.players p where p.id in (select public.season_wallet_players(h.wallet))
               order by p.updated_at desc),
         array(select p.tag from public.players p where p.id in (select public.season_wallet_players(h.wallet))
               and p.tag is not null order by p.updated_at desc),
         case when left(h.wallet, 2) = 's:' then substr(h.wallet, 3) end,
         t.balance, t.earned, t.lifetime, t.held,
         public.season_tier_for(public.season_eur(h.wallet)),
         exists (select 1 from public.players b where b.id in (select public.season_wallet_players(h.wallet)) and b.blocked),
         exists (select 1 from public.ledger l where l.wallet = h.wallet and l.status = 'wiped')
           or exists (select 1 from public.owned o where o.wallet = h.wallet and o.wiped)
  from hits h
  left join cur on true
  cross join lateral public.season_totals(h.wallet, cur.id) t
  order by h.seen desc;
$$;

create function public.season_desk_supporters()
returns table (wallet text, names text[], tags text[], eur numeric, tier text, discord_user text)
language sql stable set search_path = public as $$
  with w as (
    select pay.wallet, sum(pay.amount) as eur
    from public.payments pay
    where pay.status = 'assigned' and pay.wallet is not null
    group by pay.wallet
  )
  select w.wallet,
         array(select p.name from public.players p where p.id in (select public.season_wallet_players(w.wallet))
               order by p.updated_at desc),
         array(select p.tag from public.players p where p.id in (select public.season_wallet_players(w.wallet))
               and p.tag is not null order by p.updated_at desc),
         w.eur,
         public.season_tier_for(w.eur),
         (select d.discord_user from public.discord_links d join public.players p on p.tag = d.tag
          where p.id in (select public.season_wallet_players(w.wallet)) order by d.at desc limit 1)
  from w
  order by w.eur desc, w.wallet;
$$;

create function public.season_discord_tiers() returns table (discord_user text, tier text)
language sql stable set search_path = public as $$
  select d.discord_user, public.season_tier_for(public.season_eur(public.season_wallet_of(p.id)))
  from public.discord_links d
  join public.players p on p.tag = d.tag
  order by d.at;
$$;

-- ---- Public reads (anyone with the publishable key; nothing secret) ---------------------------------------------------

-- Each asked player's wallet's look (an item wiped or no longer owned reads as none), supporter tier, the seasons it
-- earned in and the seasons whose set it owns. At most 100 players; blocked players are left out.
create function public.season_looks(p_players uuid[])
returns table (player uuid, plate text, title text, badge text, colour text, tier text, seasons integer[], summits integer[])
language sql stable security definer set search_path = public as $$
  with asked as (
    select p.id, public.season_wallet_of(p.id) as wallet
    from public.players p
    where p.id = any ((coalesce(p_players, '{}'::uuid[]))[1:100]) and not p.blocked
  )
  select a.id,
         public.season_shown(a.wallet, k.plate),
         public.season_shown(a.wallet, k.title),
         public.season_shown(a.wallet, k.badge),
         public.season_shown(a.wallet, k.colour),
         public.season_tier_for(public.season_eur(a.wallet)),
         coalesce((select array_agg(distinct l.season order by l.season) from public.ledger l
                   where l.wallet = a.wallet and l.status = 'paid' and l.kind <> 'purchase' and l.amount > 0), '{}'),
         coalesce((select array_agg(distinct o.season order by o.season) from public.owned o
                   join public.catalogue c on c.item = o.item
                   where o.wallet = a.wallet and c.kind = 'set' and not o.wiped), '{}')
  from asked a
  left join public.looks k on k.wallet = a.wallet;
$$;

-- Wallets ranked by the current season's earned ('season') or every season's ('lifetime'): the top p_limit (at most
-- 100) and the asking player's own wallet's row, each shown by its most recently updated player row.
create function public.season_board(p_kind text default 'season', p_player uuid default null, p_limit integer default 20)
returns table (place integer, player uuid, name text, amount bigint, mine boolean)
language sql stable security definer set search_path = public as $$
  with cur as (select s.id from public.season_current() s),
  sums as (
    select l.wallet, sum(l.amount)::bigint as amount
    from public.ledger l
    where l.status = 'paid' and l.kind <> 'purchase'
      and (p_kind = 'lifetime' or l.season = (select cur.id from cur))
    group by l.wallet
    having sum(l.amount) > 0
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

-- One player's season card: the name, lifetime and this season's earned, each season it earned in or owns the set of,
-- the supporter tier, the runs on the boards and the first time the wallet played. The tag is never shown.
create function public.season_profile(p_player uuid)
returns table (name text, tag_shown boolean, lifetime bigint, earned bigint, seasons jsonb, tier text, runs integer,
               since timestamptz)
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
         (select min(p.created_at) from public.players p where p.id in (select public.season_wallet_players(me.wallet)))
  from me
  left join cur on true
  cross join lateral public.season_totals(me.wallet, cur.id) t;
$$;

-- The supporters' wall: wallets with a tier and at least one public payment, highest tier first, then by name.
create function public.season_supporters() returns table (name text, tier text)
language sql stable security definer set search_path = public as $$
  with w as (
    select pay.wallet, sum(pay.amount) filter (where pay.status = 'assigned') as eur,
           bool_or(pay.public and pay.status = 'assigned') as shown
    from public.payments pay
    where pay.wallet is not null
    group by pay.wallet
  ),
  tiered as (
    select f.name, public.season_tier_for(w.eur) as tier, f.blocked
    from w
    cross join lateral public.season_wallet_face(w.wallet) f
    where w.shown
  )
  select t.name, t.tier
  from tiered t
  join public.season_tiers st on st.id = t.tier
  where not t.blocked
  order by st.eur desc, t.name;
$$;

-- Who may call what: the four public reads for anyone; everything else for the functions' secret key only.
revoke all on function public.season_wallet_of(uuid), public.season_wallet_players(text), public.season_current(),
  public.season_totals(text, integer, date), public.season_eur(text), public.season_tier_for(numeric),
  public.season_wallet_face(text), public.season_shown(text, text), public.season_buy(text, uuid, text, integer),
  public.season_gift(text, uuid, text, text, integer, integer), public.season_link(uuid, text),
  public.season_wipe(text, boolean), public.season_start(integer, timestamptz), public.season_desk_queue(),
  public.season_desk_players(text), public.season_desk_supporters(), public.season_discord_tiers(),
  public.season_looks(uuid[]), public.season_board(text, uuid, integer), public.season_profile(uuid),
  public.season_supporters()
  from public, anon, authenticated;
grant execute on function public.season_wallet_of(uuid), public.season_wallet_players(text), public.season_current(),
  public.season_totals(text, integer, date), public.season_eur(text), public.season_tier_for(numeric),
  public.season_wallet_face(text), public.season_shown(text, text), public.season_buy(text, uuid, text, integer),
  public.season_gift(text, uuid, text, text, integer, integer), public.season_link(uuid, text),
  public.season_wipe(text, boolean), public.season_start(integer, timestamptz), public.season_desk_queue(),
  public.season_desk_players(text), public.season_desk_supporters(), public.season_discord_tiers()
  to service_role;
grant execute on function public.season_looks(uuid[]), public.season_board(text, uuid, integer),
  public.season_profile(uuid), public.season_supporters()
  to anon, authenticated, service_role;
