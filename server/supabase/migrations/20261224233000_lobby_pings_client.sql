-- Better join's second read (2026-12-24): the Co-op ping limited per place too. A made-up host id on each push pinged the role
-- at will, so each ping also keeps the caller's place (the same HMAC as lobbies.client) and pings are refused when this place,
-- or anyone in the last 2 minutes, pinged (_shared/lobbies.ts pingAllowed).
alter table public.lobby_pings
  add column client text check (client is null or client ~ '^[0-9a-f]{64}$');
create index lobby_pings_at on public.lobby_pings (at);
