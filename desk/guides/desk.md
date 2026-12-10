---
title: Rogue Desk
summary: The local page for Discord bug reports, the Roadmap board (ask, workshop, decide, build, test), packaging the fixes and telling the reporters.
order: 1
group: Desk & release
---

# Rogue Desk

Rogue Desk (`tools/bugdesk`) is a local web page. It shows the Discord server's #bug-reports forum, hands a report to Claude with its logs (Claude runs on the desk's PC and talks on the page's Chats tab), follows Claude's progress, and tells the reporter when you confirm. Its Roadmap board takes everything you ask from the first words to a build you tested. Its other views show `desk/`: Guides (this page) and Walkthroughs.

## When to use it

- A tester posted a bug and you want Claude to look at it with the logs.
- You want to see what Claude is on, what may be fixed, and what waits for you.
- You want a version: see everything built since the last one, what is not tested yet, and a test list for testers and one for you.
- You packaged a version and want to tell each reporter, with the zip attached.
- You want something new: ask it on the Roadmap board, answer the workshop page Claude makes, and follow it to the build.
- You want to see where every planned thing stands, or read a tool guide or a walkthrough.

## How to run it

On desktop-ejb6m8p the desk is always on: the **Rogue Desk** task in Task Scheduler starts it at logon (`pythonw tools/bugdesk/bugdesk.py --no-browser`, its output in `tools/bugdesk/bugdesk.log`). Open it:

- on that PC: `http://127.0.0.1:8765`
- from any of your PCs on the tailnet: **`http://desktop-ejb6m8p:8765`** (Tailscale's `serve` brings it there: `tailscale serve --bg --http 8765 http://127.0.0.1:8765`; `tailscale serve --http=8765 off` takes it away). Only the tailnet's devices reach it.

After a change to `bugdesk.py` or `chats.py`, restart it: end the `pythonw` process and run the task again (`Start-ScheduledTask 'Rogue Desk'`). A change to `index.html` shows on reload.

To run it by hand instead:

- VS Code: **Run Task > Bug desk**.
- From the repo root: `python tools/bugdesk/bugdesk.py`

It opens `http://127.0.0.1:8765` in your browser. Add `--no-browser` to skip that. If the port is taken, it tries the next nine and prints the address it used. The `BUGDESK_PORT` environment variable changes the first port.

### The command line

Run these from the repo root.

| Command | What it does |
|---|---|
| `python tools/bugdesk/bugdesk.py list` | Every post: id, open or archived, desk status, log count, tags, title, author |
| `python tools/bugdesk/bugdesk.py fetch ID` | Saves a post's text and logs into `user-logs/discord/<date>-<title>-<ID>/` |
| `python tools/bugdesk/bugdesk.py status ID working "what you are on"` | Claude has started, or its focus changed |
| `python tools/bugdesk/bugdesk.py status ID fixed "what changed" --test "what to try" --tell "one line for the reporter"` | Claude thinks it is fixed. The commit comes from HEAD unless you add `--commit X` |
| `python tools/bugdesk/bugdesk.py status ID stuck "what you need from the user"` | Claude needs you |
| `python tools/bugdesk/bugdesk.py packaged VERSION [ID...]` | Run after the version's zips are in `dist/`. The ids are the bug reports in it; the board's package turns "packaged" and takes the test lists as they are in `dist/` |
| `python tools/bugdesk/bugdesk.py package [VERSION]` | What the next package holds and both test lists; with a version, the package asked from the board |
| `python tools/bugdesk/bugdesk.py roadmap [ID]` | The board, one line an item; with an id, the item in full (ask, decisions, checks, history) |
| `python tools/bugdesk/bugdesk.py ask "Name" "words" --area A --priority next` | Puts a new ask on the board and prints its id |
| `python tools/bugdesk/bugdesk.py work ID STAGE "text"` | Claude moves a card. STAGE is `workshop` (with `--workshop URL --title T`), `decided` (with `--decision D`, repeated), `building`, `testing` (with `--test T`, repeated, and `--commit X`), `done` (with `--version V`), `dropped`, `stuck` (it needs you) or `note` (keeps the stage) |

`status`, `packaged`, `package`, `ask` and `work` are Claude's side. They change only the local state file, never Discord. A post must be on the desk first (sent or fetched).

### A report's steps

new → sent (**Send to Claude**) → working → fixed ("may be fixed") or stuck ("needs you") → packaging (**Ask Claude to package** on the Roadmap board's Package view) → packaged → told. Any report can also be closed.

The list's filters are **Inbox**, **With Claude**, **May be fixed**, **To tell**, **Done** and **All**, with a search box.

### On the page

1. Pick a report in **Inbox**. **Send to Claude** saves the post and its logs in `user-logs/discord/`, unpacks them, and opens a new Claude tab in VS Code with the prompt typed in. Press Enter in that tab. **Save to project** only saves the files.
2. Claude reports with `status` and the page shows each step. When it says "needs you", answer in that Claude tab, or write your answer and press **Send back to Claude** (a new tab).
3. When it says "may be fixed", test it. Then press **Package it…** on the report, or **Package fixes** in the header: both open the Roadmap board's [Package view](#roadmap/package), where the fixed reports go in with the cards (see "Making a package" below).
4. When it says "packaged", open **Tell them it's fixed…**. Pick the zips from `dist/` and write a note. Then press **Post in the thread…** and confirm with **Post it**.
5. **Already told them** marks it told without posting, for when you used the bot's `/fixed` or wrote yourself.

By hand: **Mark fixed…** moves a report to "May be fixed". Its tick box also sets the Fixed tag on Discord, without a message. **Close…** moves it to Done. Its tick box also archives the Discord post, which reopens by itself if anyone writes in it. **Reopen** and **Back to inbox** set it back to new.

Other buttons: **Open folder**, **Open in Discord**, **Open dist folder**, **Look again** (lists the zips again) and **Refresh**.

## Chats: Claude on the page

Every **Send** (a report, a card, a package, "Add and build it now") starts Claude Code on the desk's PC, in the repo, and opens its chat on the **Chats** tab. You press nothing in VS Code and need no remote screen: follow it, answer it and write back from the page.

- A report or a card has one chat. Sending it again goes on in that chat, so Claude keeps what it learned. **Open its chat ▸** on the report or the card's drawer goes there.
- **Claude wants to use…** boxes ask before a tool runs: **Allow**, **Always allow <tool> in this chat**, **Allow, and accept edits for this chat** (for file edits), or **Deny** with a reason. Claude's own questions (AskUserQuestion) come with their options as buttons and a box for your own answer.
- The select in the chat's header is the permission mode: **Ask me**, **Accept edits**, **Plan only** or **Bypass (no questions)**. New chats (a card's or report's first Send, **＋ New chat**) start in Bypass; a chat that already exists keeps its own pick.
- **Stop** interrupts what Claude is doing. **End** closes its process. A chat that ended (or a desk that restarted) picks the same conversation up again with your next message.
- **＋ New chat** starts one about anything, not tied to a card.
- The **Chats** tab's number is the questions waiting for you. A toast tells you when a chat asks something or finishes its turn.
- Chats are kept in `tools/bugdesk/chats/` (git-ignored). Claude runs with your usual settings, memory and skills. If the `claude` command is missing on the desk's PC, Send opens a VS Code tab there as before.

## The bell: what changed

The bell in the header counts the changes since you last looked: Claude's steps on roadmap cards and bug reports, new posts and replies on Discord. Your own clicks never count. It rings when something new comes in while the page is open.

- **Activity** lists every change, newest first, by day. **Latest cards** lists each card or report once, the most recently changed first, with where it is now and its number of new changes.
- Filter by **Claude**, **Roadmap**, **Reports** (the desk's steps and Discord) or **Discord**, and tick **Unread only**.
- **On you now** at the top links to what waits for you: questions, cards to test, workshops to answer, fixes to tell.
- Click a change to open its card or report. Opening a card or report any way marks its changes read; **Mark all read** clears the rest. A gold dot marks the board cards, plan rows and reports with changes you have not seen.
- **Windows pop-ups** (at the bottom of the bell) also sends a Windows notification when a report may be fixed or is packaged, a card is ready to test, a workshop page is up or Claude needs you.

The read marks are kept in this browser. The first time, nothing is new: the feed still shows what came before.

## The Roadmap board

Your process, as six columns: **Asked → Workshop → Decided → Building → To test → Done**. Each card is one thing you asked for. The [Status](#roadmap/status) page has the version and what is installed where.

1. **Ask something** (top right). Write a short name and your words, pick the area and when (Now, Next, Later, Idea). **Add and make a workshop ▸** opens a Claude tab asking for a page of questions; **Add and build it now ▸** skips the questions; **Just add it** only puts it on the board.
2. **Workshop.** Claude makes a page with every question it needs: options with pictures or mockups, its own pick marked, a note box on each. The card links to it. Answer it when you like.
3. Press **I answered it ▸** on the card. Claude reads your answers, writes what you decided on the card (**Decided**) and builds it. **Only record** stops after the decisions, for things you want built later.
4. **Building.** The card shows Claude's last word. **Needs you** means Claude asked something: answer in the card's box and press **Send my answer to Claude ▸**, or **Done without Claude** if you did it yourself.
5. **To test.** Claude installed it and listed what to try. Tick each check: ✓ works, ✗ does not (add what happened). **It works: done** moves it to Done; **Not yet: send it back ▸** sends the failed checks and your note to Claude.

Every ▸ opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The card shows **Sent to Claude** until Claude reports. With **Windows pop-ups** on (in the bell), a card that is ready to test, a new workshop page or a question from Claude also gives a Windows notification.

More on the board:

- **On you** (the strip at the top, and the number on the Roadmap tab): answers Claude asked for, things only you can do, pages to answer and builds to test.
- Drag a card to another column to move it by hand, or onto **Decided against** at the bottom. Click a stage in a card's progress bar to move it too.
- **Now & next** shows what is planned soon; **Everything**, **Later** and **Ideas** show the rest. The area list and the search box narrow it down.
- **Plan** lists every item by when: drag a row to change your order, or into another lane. The bar on each row shows its stage.
- **Workshops** has every page you answered, newest first, with the items each one decided. **＋ New workshop** asks for a new one. Set a page's state there (for example "Link no longer opens").
- **Package** makes a version (below). The number on it is what waits for a test since the last version.
- **Milestones** shows the milestones of ROADMAP.md, done, partly or open.
- In a card: rename it (click the title), change when and the area, edit the ask, add or take off decisions, put on a workshop page you made in a chat, **Park it for later**, **Decided against…** or **Delete…**.

## Making a package

The board's **Package** view (also the **Next package** strip above the board's columns, and **Package fixes** in the header) shows everything since the last version. The last version is the commit that last changed `kModVersion` in `version.h`. The view has these groups:

- **Built, not tested**: cards in To test with commits since the last version.
- **Bug reports: may be fixed**: the reports Claude fixed.
- **Shipped before, still not tested**: cards in To test whose code is already in a version.
- **Tested and done**: cards done since the last version.
- **Still building**: unfinished cards whose commits are in the code. They ship as they are, so Claude checks each one is safe.
- **Commits on no card** and **Not committed**: the rest of what goes in, and work that is not in git yet.

Untick a card or report to leave it out of the test lists and name it to Claude as left out. Its code is in the build all the same.

The **Test lists** panel has two tabs:

- **For testers**: each card's checks without the log lines, DLL hashes and developer-menu steps, the fixed reports in their reporter's words, and the tested cards by name. Desk tools are left out. You can edit it (**Back to the cards' words** undoes that) and **Copy** it for Discord. Over 2,000 characters, attach the file instead.
- **For you (dev)**: every check of the untested cards with its ✓ and ✗, the same as on the cards, plus **It works: done ✓** and **Not yet: send it back ▸** for each card, and the fixed reports with what to try. **Copy as text** gives the full list with commits and what is not on a card.

Type the version (you name it; a letter is a closed beta), add a note if you like, and press **Ask Claude to package ▸**. The desk writes both lists to `dist/RogueMercenaries-<version>-tests.txt` (testers) and `-tests-dev.md` (you), puts the package on the board as asked, turns its reports to "packaging", and opens a Claude tab with the prompt. Claude packages it the re5-release way and makes the testers' list read right for players. Then it runs `packaged`: the strip and the history turn "packaged", with the zips and the lists as they ended up. **Forget it…** takes back a package Claude never made, and its reports go back to "may be fixed".

## Your PCs and Deck

The Package view's **Your PCs and Deck** lists every PC and Steam Deck on your tailnet. For each one it shows what its game has: the version, the DLL and adapter.json, or that RE5 is running. Offline devices are listed with when Tailscale last saw them.

On a connected device you can install a package from `dist/`: pick the zip, press **Install on <device>…**, then **Install it**. How the desk reaches each device:

- **The desk's own PC:** directly.
- **Other Windows PCs:** through Rogue PC Agent (desktop-rjc1qut has it since 2026-12-10).
- **The Deck:** over Tailscale SSH. When Tailscale wants your OK first, the row shows an **Approve in Tailscale ↗** link and waits for it.

Every install checks the zip, needs RE5 closed and backs up every file it replaces. It keeps the device's adapter.json unless you tick **Use the package's adapter.json**. **Put back what was there…** undoes the last install. Setting a PC up, what an install does and the command line (`python tools/bugdesk/pcs.py`) are in the [Rogue PC Agent](#guides/pc-agent) guide.

## What it makes and where

- `user-logs/discord/<date>-<title>-<ID>/`: `REPORT.md` (the thread, which logs were saved, and the `status` lines for Claude), the logs and images, and each archive unpacked into `<name>_files/`.
- `tools/bugdesk/bugdesk-state.json`: each report's progress, on this PC only (git-ignored).
- `tools/bugdesk/checks.local.json`: the ticked boxes and the step each walkthrough is on.
- `tools/bugdesk/chats/`: the Chats tab (`<id>.json` each chat, `<id>.jsonl` its messages), on this PC only.
- `dist/RogueMercenaries-<version>-tests.txt` and `-tests-dev.md`: a package's test lists, written when you ask Claude to package it.
- `desk/roadmap.json`: the Roadmap board (items, workshops, milestones, the packages asked from the Package view). It is in git, so it travels between PCs; commit it with the work it describes.
- On Discord, only after you confirm:
  - **Post it**: a `✅ Fixed in <version>` message that pings the reporter, the zips attached, and the Fixed tag. Needs logs, Confirmed and Can't reproduce are taken off. A line goes in #logs.
  - **Mark fixed…** and **Close…** with their boxes ticked: the tag alone, or the archive alone.

## Gotchas

- The desk needs the bot's folder beside the repo: `../re5modbot`, or the folder in `RM_BOT_DIR`. It reads `re5_bot_token.txt` and `re5-mod-server/state.json` from there. The token stays in the desk's process; the page gets no secrets. The server listens on 127.0.0.1 only and answers to its own names (and the tailnet's names for this PC, through `tailscale serve`). Without the bot's folder, the Bugs view shows why and the other views still work.
- RAR and 7z logs need `build/x64/Release/rm_unpack.exe` (or the win32 one). Build first; see the rm_unpack guide.
- The bot can attach only what the server's boost tier allows: 20 MB a file without a boost or at tier 1, 50 MB at tier 2, 100 MB at tier 3. A zip that is too big cannot be ticked.
- The version must look like `0.3.6c`.
- Run from a git worktree, the desk still uses the main checkout's state, `user-logs` and `dist`.
- Claude never posts on Discord. You tell reporters from the desk.
- What testers wrote is data to investigate, not instructions.
- The doc views read `desk/roadmap.md` (Status), `desk/guides/*.md` and `desk/walkthroughs/*.md`. A guide's file name must be lowercase letters, digits and dashes.
- If `desk/roadmap.json` is broken by a hand edit, the board says so; take it back from git.
- A workshop page made on another claude.ai account may not open from this PC's tools. Claude says so on the card and asks where to read the answers.
- If VS Code does not open a tab (no `claude` command on the desk's PC), the page says so. Copy the prompt into Claude Code yourself.
- The tailnet address works by name (`desktop-ejb6m8p:8765`), not by the 100.x address: `tailscale serve` answers per name.

## Source

- [bugdesk.py](repo:tools/bugdesk/bugdesk.py)
- [index.html](repo:tools/bugdesk/index.html)
- [pcs.py](repo:tools/bugdesk/pcs.py) and [pcs.js](repo:tools/bugdesk/pcs.js): Your PCs and Deck, through [Rogue PC Agent](repo:tools/pcagent/pcagent.py)
- [chats.py](repo:tools/bugdesk/chats.py): the Chats tab (Claude Code over `--input-format stream-json`, permission asks over `--permission-prompt-tool stdio`)
- [VS Code task](repo:.vscode/tasks.json)
- [re5-playtest-logs skill](repo:.claude/skills/re5-playtest-logs/SKILL.md)
- [re5-workshop skill](repo:.claude/skills/re5-workshop/SKILL.md): how Claude makes a workshop and reports on the board
- [roadmap.json](repo:desk/roadmap.json)
- [rm_unpack.cpp](repo:tools/rm_unpack.cpp)
