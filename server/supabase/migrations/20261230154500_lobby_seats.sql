-- An earlier client can still post the lobby without a count.
alter table public.lobbies
  add column members smallint,
  add column capacity smallint,
  add constraint lobby_seat_count check (
    (members is null and capacity is null) or
    (members is not null and capacity is not null and capacity between 2 and 4 and members between 1 and capacity)
  );
