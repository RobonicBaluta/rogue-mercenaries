-- Runs held for a look, and the review list on Rogue Desk (the Cheaters workshop, 2026-12-17,
-- https://claude.ai/artifact/71TMiAFKCJnzc1Qq5P4mer). A run over the rules' ceilings, or with the game's trainer marks, arrives
-- held (functions/submit, functions/_shared/receipt.ts reviewReason): hidden, unpaid, with why. The desk's review list
-- (functions/season-desk, functions/_shared/review.ts) approves it (back on the boards, paid), hides it (its BOUNTY taken back)
-- or blocks its player. The player reads what happened to their runs from functions/notices.
alter table public.runs
  add column if not exists review text check (review in ('held', 'approved', 'hidden')),
  add column if not exists review_why text check (char_length(review_why) <= 300),
  add column if not exists reviewed_at timestamptz;

create index if not exists runs_review_held on public.runs (id) where review = 'held';
create index if not exists runs_review_player on public.runs (player_id, id) where review is not null;

-- Players' reports land in the same list; closing one keeps it, with what came of it.
alter table public.reports
  add column if not exists closed_at timestamptz,
  add column if not exists outcome text check (outcome in ('fine', 'hidden', 'blocked'));

create index if not exists reports_open on public.reports (id) where closed_at is null;
