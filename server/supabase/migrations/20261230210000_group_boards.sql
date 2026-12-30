-- Each player posts their own record. The team strip uses only independently
-- posted, visible records. No client can submit a list of credited teammates.
alter table public.runs drop constraint runs_players_check,
  add constraint runs_players_check check (
    players in (1,2) or (players in (3,4) and online and board = 'runs'
      and not paired and coalesce((receipt ->> 'group_seat') in ('0','1','2','3'),false)
      and (players = 4 or receipt ->> 'group_seat' <> '3'))
  );

create or replace function public.board_squad(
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
returns setof jsonb
language sql stable security invoker set search_path = '' as $$
  select to_jsonb(b) || jsonb_build_object('team', coalesce((
    select jsonb_agg(jsonb_build_object('name',q.name,'character',q."character",'skin',q.skin) order by q.seat)
    from (
      select distinct on (r.receipt ->> 'group_seat') r.receipt ->> 'group_seat' as seat,
             e.name, e."character", e.skin
      from public.board_entries e join public.runs r on r.id=e.id
      where r.run_id=b.run_id and r.players=b.players and r.online and r.player_id<>me.player_id
        and r.receipt ->> 'group_seat' <> me.receipt ->> 'group_seat'
      order by r.receipt ->> 'group_seat', r.id
    ) q
  ),'[]'::jsonb))
  from public.board_view5(p_board,p_period,p_day,p_length,p_players,p_endless,p_by_arenas,p_character,
                          p_player,p_limit,p_around,p_em,true,p_coop_day) b
  join public.runs me on me.id=b.run
  where p_players in (3,4) and p_board='runs'
  order by b.place;
$$;
