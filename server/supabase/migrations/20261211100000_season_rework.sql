-- The Season Shop Rework (server/supabase/SEASON.md; desk card seasonal-shop; the user's answers on the Season Shop Rework
-- workshop, 2026-12-11, https://claude.ai/artifact/J4p9zLjrKtm5DHpriR4p6h). Applied after 20261210160000_achievements.sql
-- and before the catalogue it needs (20261211100100_season_catalogue.sql, written by scripts/season_sync.py).
--  - Gun finishes: catalogue kind 'finish', a gun's own model recoloured (gun: one of season.json's guns, finish: its look),
--    worn one per gun (looks.finishes {"<gun>": "<item>"}); season_looks answers them.
--  - The season's two drops: catalogue.available_from, on sale from then (season_buy and season_gift answer 'soon' before).
--  - Items a run earns (the Uroboros M92F: beat Uroboros Wesker at Ascension 10): owned via 'earned'.
--  - season_restart_test: a test season starts over at 0 and stays a test season ("The test season starts over at 0 when
--    the new prices go in"); season_start still starts it for real at the public release.

alter table public.catalogue drop constraint if exists catalogue_kind_check;
alter table public.catalogue add constraint catalogue_kind_check
  check (kind in ('plate', 'title', 'badge', 'colour', 'album', 'set', 'finish'));
alter table public.catalogue
  add column gun text,
  add column finish text,
  add column available_from timestamptz;
alter table public.catalogue add constraint catalogue_finish_check
  check ((kind = 'finish') = (gun is not null and finish is not null));

alter table public.owned drop constraint if exists owned_via_check;
alter table public.owned add constraint owned_via_check
  check (via in ('buy', 'gift', 'set', 'achievement', 'event', 'earned'));

-- The finishes worn, one per gun: {"m92f": "w1-fin-m92f-gold"}.
alter table public.looks add column finishes jsonb not null default '{}'::jsonb;

-- A look's finishes as shown: each only while the wallet owns it and it is not wiped.
create function public.season_shown_finishes(p_wallet text, p_finishes jsonb) returns jsonb
language sql stable set search_path = public as $$
  select coalesce(jsonb_object_agg(f.key, f.value), '{}'::jsonb)
  from jsonb_each_text(case when jsonb_typeof(p_finishes) = 'object' then p_finishes else '{}'::jsonb end) f
  where public.season_shown(p_wallet, f.value) is not null;
$$;

-- season_buy as 20261210140000 made it, with the drops: an item before its available_from answers 'soon'.
create or replace function public.season_buy(p_wallet text, p_player uuid, p_item text, p_season integer) returns jsonb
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
  if c.available_from is not null and c.available_from > now() then
    return jsonb_build_object('code', 'soon', 'balance', bal, 'from', c.available_from);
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

-- season_gift as 20261210140000 made it, with the drops ('soon').
create or replace function public.season_gift(p_from text, p_player uuid, p_to text, p_item text, p_season integer, p_per_day integer)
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
  if c.available_from is not null and c.available_from > now() then
    return jsonb_build_object('code', 'soon', 'balance', bal, 'from', c.available_from);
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

-- season_link as 20261210140000 made it, the look's finishes moving with it (a look already on the Steam wallet wins).
create or replace function public.season_link(p_player uuid, p_steam text) returns jsonb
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
    insert into public.looks (wallet, plate, title, badge, colour, finishes, updated_at)
    select v_to, k.plate, k.title, k.badge, k.colour, k.finishes, now() from public.looks k where k.wallet = v_from
    on conflict (wallet) do nothing;
    delete from public.looks where wallet = v_from;
    update public.payments set wallet = v_to where wallet = v_from;
    update public.wiped_runs set wallet = v_to where wallet = v_from;
  end if;
  delete from public.link_codes where player_id = p_player;
  return jsonb_build_object('code', 'ok', 'wallet', v_to, 'moved', moved);
end;
$$;

-- season_looks as 20261210140000 made it, with each player's finishes (only those the wallet owns, not wiped).
drop function public.season_looks(uuid[]);
create function public.season_looks(p_players uuid[])
returns table (player uuid, plate text, title text, badge text, colour text, tier text, seasons integer[], summits integer[],
               finishes jsonb)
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
                   where o.wallet = a.wallet and c.kind = 'set' and not o.wiped), '{}'),
         public.season_shown_finishes(a.wallet, k.finishes)
  from asked a
  left join public.looks k on k.wallet = a.wallet;
$$;

-- A season's items come off every look (the four slots and the finishes): season_start and season_restart_test.
create function public.season_unwear(p_id integer) returns void
language sql set search_path = public as $$
  update public.looks k set
    plate = case when k.plate in (select c.item from public.catalogue c where c.season = p_id) then null else k.plate end,
    title = case when k.title in (select c.item from public.catalogue c where c.season = p_id) then null else k.title end,
    badge = case when k.badge in (select c.item from public.catalogue c where c.season = p_id) then null else k.badge end,
    colour = case when k.colour in (select c.item from public.catalogue c where c.season = p_id) then null else k.colour end,
    finishes = coalesce((select jsonb_object_agg(f.key, f.value) from jsonb_each_text(k.finishes) f
                         where f.value not in (select c.item from public.catalogue c where c.season = p_id)), '{}'::jsonb),
    updated_at = now();
$$;

-- What starting a season over clears (season_start, season_restart_test): its ledger rows, items, the looks of its items
-- and its wipes' records; for the first season, its test time's achievements too (their titles and badges are its items).
create function public.season_clear(p_id integer) returns jsonb
language plpgsql set search_path = public as $$
declare
  n_ledger integer;
  n_owned integer;
  n_ach integer := 0;
begin
  delete from public.ledger where season = p_id;
  get diagnostics n_ledger = row_count;
  perform public.season_unwear(p_id);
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
  return jsonb_build_object('ledger_deleted', n_ledger, 'owned_deleted', n_owned, 'achievements_deleted', n_ach);
end;
$$;

-- season_start as 20261210160000 made it (the finishes come off with the rest).
create or replace function public.season_start(p_id integer, p_at timestamptz) returns jsonb
language plpgsql set search_path = public as $$
declare
  s public.seasons;
  cleared jsonb;
begin
  select * into s from public.seasons where id = p_id for update;
  if not found then raise exception 'no season %', p_id; end if;
  if not s.test then raise exception 'season % is not a test season (started already)', p_id; end if;
  if p_at is null or p_at >= s.ends_at then raise exception 'season % would start after its end', p_id; end if;
  cleared := public.season_clear(p_id);
  update public.seasons set starts_at = p_at, test = false where id = p_id;
  return jsonb_build_object('season', p_id, 'starts_at', p_at) || cleared;
end;
$$;

-- The closed beta's season starts over at 0 and stays a test season (its start and end as they were). Only a test season
-- (a started one is refused). Run by hand: select public.season_restart_test(1).
create function public.season_restart_test(p_id integer) returns jsonb
language plpgsql set search_path = public as $$
declare
  s public.seasons;
begin
  select * into s from public.seasons where id = p_id for update;
  if not found then raise exception 'no season %', p_id; end if;
  if not s.test then raise exception 'season % is not a test season (started already)', p_id; end if;
  return jsonb_build_object('season', p_id, 'test', true) || public.season_clear(p_id);
end;
$$;

revoke all on function public.season_shown_finishes(text, jsonb), public.season_unwear(integer), public.season_clear(integer),
  public.season_start(integer, timestamptz), public.season_restart_test(integer), public.season_looks(uuid[])
  from public, anon, authenticated;
grant execute on function public.season_shown_finishes(text, jsonb), public.season_unwear(integer), public.season_clear(integer),
  public.season_start(integer, timestamptz), public.season_restart_test(integer)
  to service_role;
-- The public read, as before.
grant execute on function public.season_looks(uuid[]) to anon, authenticated, service_role;
