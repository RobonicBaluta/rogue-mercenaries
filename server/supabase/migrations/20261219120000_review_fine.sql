-- A run the desk looked at and left on the boards (the Interactive Leaderboard workshop, 2026-12-19,
-- https://claude.ai/artifact/6yuPBU8QJw6NMkjqt8Zbmu: the Boards tab's "Fine"): review = 'fine'. It stays on the boards, the
-- recheck leaves it (it checks runs never reviewed), and the player's notices never list it (they list held, hidden and
-- approved runs): a run called fine was never off the boards, so there is nothing to tell. Held for a look later, it goes
-- held as any other run (functions/_shared/review.ts hold).
alter table public.runs drop constraint if exists runs_review_check;
alter table public.runs add constraint runs_review_check check (review in ('held', 'approved', 'hidden', 'fine'));
