-- The WARDROBE on the boards (desk card wardrobe, 2026-12-14; the user: "the wardrobe should be applied to the leaderboards
-- too"). The achievements' looks a PC wears (rm/achievement_looks.h: titles, plates and banners, badges and emblems, name
-- colours the PC-counted achievements give) were shown only where the player plays (the lobby, Browse Hosts, the partner's
-- HUD, the run's end); the boards kept the season's. Now the game sends them (functions/season `wear_pc`), the function
-- keeps each one the wallet's claims (ach_claims) have and stores them in looks.pc ({"plate": "<item>", ...}, only the
-- slots worn), and season_looks shows them over the season's, slot by slot, as the game does (rm::looks::Combined). A
-- game from before it draws them too (0.3.8a on knows their ids). Only the function writes looks (service role), so
-- what is stored was checked. Postgres 15 or newer; applied again it changes nothing.

alter table public.looks add column if not exists pc jsonb not null default '{}'::jsonb;

-- A stored achievement look in `slot` (null none): an item id, as the function wrote it.
create or replace function public.season_pc_shown(p_pc jsonb, p_slot text) returns text
language sql immutable set search_path = public as $$
  select case when jsonb_typeof(p_pc -> p_slot) = 'string' and (p_pc ->> p_slot) ~ '^[a-z0-9][a-z0-9-]{0,63}$'
              then p_pc ->> p_slot end;
$$;

-- season_looks as 20261211100000 made it, the PC's achievement looks over the season's (same columns: no drop).
create or replace function public.season_looks(p_players uuid[])
returns table (player uuid, plate text, title text, badge text, colour text, tier text, seasons integer[], summits integer[],
               finishes jsonb)
language sql stable security definer set search_path = public as $$
  with asked as (
    select p.id, public.season_wallet_of(p.id) as wallet
    from public.players p
    where p.id = any ((coalesce(p_players, '{}'::uuid[]))[1:100]) and not p.blocked
  )
  select a.id,
         coalesce(public.season_pc_shown(k.pc, 'plate'), public.season_shown(a.wallet, k.plate)),
         coalesce(public.season_pc_shown(k.pc, 'title'), public.season_shown(a.wallet, k.title)),
         coalesce(public.season_pc_shown(k.pc, 'badge'), public.season_shown(a.wallet, k.badge)),
         coalesce(public.season_pc_shown(k.pc, 'colour'), public.season_shown(a.wallet, k.colour)),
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

-- season_link as 20261211100000 made it, the PC's looks moving with the rest. A look already on the Steam wallet wins
-- slot by slot (and gun by gun), the holding wallet's filling the empty ones: wear_pc now makes rows with only `pc`, and
-- "do nothing" would have dropped the linking install's season look and finishes.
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
    insert into public.looks as k (wallet, plate, title, badge, colour, finishes, pc, updated_at)
    select v_to, h.plate, h.title, h.badge, h.colour, h.finishes, h.pc, now() from public.looks h where h.wallet = v_from
    on conflict (wallet) do update set
      plate = coalesce(k.plate, excluded.plate), title = coalesce(k.title, excluded.title),
      badge = coalesce(k.badge, excluded.badge), colour = coalesce(k.colour, excluded.colour),
      finishes = excluded.finishes || k.finishes,
      pc = case when k.pc = '{}'::jsonb then excluded.pc else k.pc end,
      updated_at = now();
    delete from public.looks where wallet = v_from;
    update public.payments set wallet = v_to where wallet = v_from;
    update public.wiped_runs set wallet = v_to where wallet = v_from;
  end if;
  delete from public.link_codes where player_id = p_player;
  return jsonb_build_object('code', 'ok', 'wallet', v_to, 'moved', moved);
end;
$$;

revoke all on function public.season_pc_shown(jsonb, text) from public, anon, authenticated;
grant execute on function public.season_pc_shown(jsonb, text) to service_role;
-- The public read, as before (create or replace keeps its grants; said again for a fresh database).
revoke all on function public.season_looks(uuid[]) from public;
grant execute on function public.season_looks(uuid[]) to anon, authenticated, service_role;
