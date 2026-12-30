---
name: re5-workshop
description: Take a Rogue Desk roadmap item through the user's process (ask -> workshop -> decide -> build -> test): make the workshop page that asks the user every question, read their answers, build, and report each step on the desk with bugdesk.py work. Use when a prompt names a roadmap item or desk id, when the user asks for "a workshop", "a page with options", or says they answered one, and whenever new work starts from the user's ask. Rogue Desk may run this through Claude Code or Codex; bugdesk.py work records the provider that launched it.
---

# Roadmap items and workshops

The user's process: **they ask something, we make a workshop, they decide, we build, they test.** Rogue Desk's Roadmap
board (`tools/bugdesk`, data in `desk/roadmap.json`, in git) shows each item's stage: Asked, Workshop, Decided, Building,
To test, Done (or Decided against). The page's send buttons start the selected Claude Code or Codex chat; you move the card with
`bugdesk.py work` from the repo root. The page polls every 4 s, so each report shows at once.

## Read the item first

    python tools/bugdesk/bugdesk.py roadmap ID      the ask, where it came from, the workshop, decisions, checks, history
    python tools/bugdesk/bugdesk.py roadmap         every item, one line each

A new ask that is not on the board yet (from chat): `python tools/bugdesk/bugdesk.py ask "Short name" "their words" --area A
--priority now|next|later|idea --source "You, <date>: \"<quote>\""`. It prints the id. Areas: gameplay, bosses,
characters, weapons, online, menus, maps, fixes, tools, publishing.

## Report every step

    python tools/bugdesk/bugdesk.py work ID workshop "what the page asks" --workshop URL --title "Page title"
    python tools/bugdesk/bugdesk.py work ID decided "one line" --decision "..." --decision "..."
    python tools/bugdesk/bugdesk.py work ID building "what you are on"         when you start and when the focus changes
    python tools/bugdesk/bugdesk.py work ID stuck "the question"               the card says Needs you; then stop and wait
    python tools/bugdesk/bugdesk.py work ID note "progress"                    keeps the stage
    python tools/bugdesk/bugdesk.py work ID testing "what changed" --test "one thing to try" --test "..." --commit HASH
    python tools/bugdesk/bugdesk.py work ID done "In 0.3.7" --version 0.3.7    only when the user says it works or ships

Any stage report clears the card's Needs you, so report `stuck` again if the question is still open. From a git
worktree too, it writes the main checkout's `desk/roadmap.json` (the one the page reads): commit it there with the work. `--link repo:path` (or `https://...`, `#guides/x`) adds a link to the card.

## Make the workshop page

When the prompt says "make a workshop", publish an interactive page, link it to the card and wait for the user to answer. Keep any design document as supporting material.

### Local Rogue Desk page for Codex or a local workshop

Use the main checkout's `desk/workshops/ID.json`. Follow `desk/workshops/animation-improvements-that-really-shine.json` for the format. The existing page adds the progress bar, suggested picks, note boxes, ideas, copy button, saving and provider handoff.

- Set `title`, `intro` and an optional `hero` with `clip` or `image`, `title` and `caption`.
- Give each entry in `questions` an `id`, `title`, `hint`, two to four `options` with `id`, `title` and `detail`, the suggested option ID in `pick` and a short `why`. Use lowercase slugs and preserve IDs and meanings once published. Cover the trade-offs in player terms.
- For visual choices, put pictures in `desk/workshops/ID/` and set `image` to a lowercase PNG, JPG or WebP filename and `alt` to a description. A move option can instead use `clip` with an existing build/moves tag. For a contact sheet use `sheet` on a question. Check that the actual files are available on the Desk PC.
- Register with `python tools/bugdesk/bugdesk.py work ID workshop "what the page asks" --workshop /workshops/ID --title "Page title"`. Give the user the clickable Desk URL. The same page opens on their other devices through the private Desk address.
- Answers save in the Desk's private chat directory. `python tools/bugdesk/bugdesk.py roadmap ID` shows the current draft. Wait for submission. Use the submitted picks, notes and ideas attached to that send. Follow the record or build choice below.

### Claude-hosted workshops

The page is an HTML artifact published with the Artifact tool (or the `mcp__claude-artifacts__*` tools), **never a Claude
Doc** (the user, 2026-12-09: "when we ask to make a workshop we want an artifact with options like the other ones we
had"). Claude Code turns those tools off in `-p` sessions unless `CLAUDE_CODE_ARTIFACT=1`; the desk's chats set it
(`tools/bugdesk/chats.py`, from the desk's next restart). No artifact tools in your session: say so and stop, don't
fall back to a Doc. Declaring the page's `db` and `user` capabilities needs the user's approval for each call (the
prompt reaches the desk page as Allow/Deny). Keep the page's source in `build/workshops/<desk id>/page.html` (git-ignored);
`build/workshops/smaller-improvements/page.html` is a full example: Kijuju Heat look, mockups in HTML, picks, notes,
quick picks, the answers store and a copy box for when the store can't be reached.

1. Read the item, the code and notes it touches, and the earlier pages it builds on (the Workshops view lists every
   page; memory has each page's store layout). Decide everything that needs no guidance yourself.
2. Ask only what the user must decide, and ask it all at once: one page, every question. Each question:
   - two to four options, **your pick marked** (with a one-line why), the trade-off of each in player terms;
   - a picture where a look is involved: a mockup in the game's style, a frame from the game, an item picture from
     `scripts/gun_pictures`, or a Design canvas when a whole screen is the question;
   - a note box: their note often changes the answer more than the pick.
   Add a card for their own ideas (`ideas/<id>`).
3. Keep the answers in the page's store: `answers/<question id>` = `{choice, note, at}`, written as they click (the
   artifact `db` capability with `user`). The pages so far use the Kijuju Heat look (dark, gold, rust, olive), the same
   as the desk.
4. Publish it, then run `work ID workshop ... --workshop URL --title "..."` and stop: build nothing until they answer.
   Give the link once in your reply. A page that only collects a few questions for other work goes on the questions page
   instead (memory: questions-as-artifact).

## After "I answered it"

1. Read every answer, note and idea from the submitted local workshop or the hosted page's store (`answers/`, `ideas/`) and comments. If the user pasted a copy from a hosted page, use it. If answers are inaccessible, report `stuck` and ask for a copy.
2. Record what they decided, in their terms: `work ID decided "..." --decision "..."` (one per decision; their notes
   included). A note that contradicts the pick wins: ask with `stuck` if it is unclear.
3. "Read and build": go on to building. "Only record": stop there.

## Build, then hand over a test

Build as the other skills say (`re5-build-test`, `re5-reverse-engineering` before touching the game's code,
`re5-pc-test-install` to install). Then `work ID testing "what changed" --test ... --commit HASH`: one `--test` per thing
the user can check in game, each with what they should see. If this build changes what another online card's check looks at
(desk/check_guide.json's "eyes" ones are asked in game, and an answer stands until then), name it: `bugdesk.py reask CARD#N`. Add the TESTING.md row too. The user ticks each check on the
card; "Not yet" sends you the failed checks with their notes (read the logs first: `re5-playtest-logs`).

## Rules that stay

- The user's words are the source: quote them in `--source` and in decisions.
- Never move a card to Done yourself unless the user said it works or it shipped in a version they named.
- When the user can test, do not open the game: install and hand over the checks (memory: shared-pc-testing).
- Commit `desk/roadmap.json` with the work it describes; the release skill updates the board for each version.
