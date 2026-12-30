---
title: Rogue Desk
summary: The local page for Discord bug reports, the Roadmap board (ask, workshop, decide, build, test), packaging the fixes and telling the reporters.
order: 1
group: Desk & release
---

# Rogue Desk

Rogue Desk (`tools/bugdesk`) is a local web page. It shows the Discord server's #bug-reports forum, hands reports and roadmap cards to Claude Code or Codex on the desk's PC, follows their progress in the Chats tab, and tells reporters when you confirm. Its Roadmap board takes everything you ask from the first words to a build you tested. Its other views show `desk/`: Guides (this page) and Walkthroughs.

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

## Chats: Claude Code and Codex on the page

Every **Send** starts the selected provider on the Desk PC and opens its chat in **Chats**. Choose **Claude Code** or **Codex** under **New sends** on the Roadmap, in a card or in Chats. These controls share one setting. If Codex is installed when the Desk first starts, it is the default.

- **Existing cards** keep their history, links, decisions and checks. Pick **Codex** and expand **Continue with Codex**, then press **Send follow-up**. The first send opens a Codex conversation for this card. Later sends resume it. Each provider keeps its own chat transcript. Add any details that only appeared in the previous conversation to your note. If another agent is working on this card, wait for it to finish or press **Stop** in its chat first.
- Permission prompts appear in the chat. Claude Code asks before tools run; Codex asks before commands, file changes or extra permissions when its sandbox requires it. **Allow**, **Always allow … in this chat**, and **Deny** answer both providers' supported requests. User questions appear with their options.
- The select in the chat's header is the permission mode: **Ask me**, **Accept edits**, **Plan only** or **Bypass (no questions)**. New chats start in Bypass. Claude applies a mode change immediately; Codex applies it to the next turn.
- **Stop** interrupts what the provider is doing. **End** closes its process. A chat that ended (or a desk that restarted) resumes the same provider's conversation with your next message.
- **＋ New chat** starts one about anything, not tied to a card.
- The **Chats** tab's number is the questions waiting for you. A toast tells you when a chat asks something or finishes its turn.
- Chats are kept in `tools/bugdesk/chats/` (git-ignored). Each provider uses its installed settings and skills. If neither command is available, Send opens the Claude Code VS Code tab as before.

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

1. **Ask something** lets you name a card, describe it and choose an area and priority. **Add and make a workshop** asks the selected agent for a questionnaire. **Add and build it now** skips the questions. **Just add it** puts it on the board.
2. **Open workshop** opens the questionnaire from the card or the **Workshops** gallery. The [animation card](#roadmap/item/animation-improvements-that-really-shine) links to original move clips and timing diagrams. Local workshops save picks, notes and ideas on the Desk PC as you go.
3. On a local page, review the picks and choose **Send to** for this submission. **Only record** asks the agent to add the decisions to the card. **Read and build** also starts development. The card has equivalent **Record decisions only** and **Read answers and build** actions. For an older hosted page, copy the answers into the card note if Codex cannot access them.
4. **Building** shows the latest update. If **Needs you** appears, answer in the box and send it to the selected agent.
5. In **To test**, tick each check and add details about any failure. **It works: done** moves the card to Done. **Not yet: send it back** sends the failed checks and your note to the selected agent.

The card shows who received the request until that agent reports. With **Windows pop-ups** on in the bell, the Desk also sends a Windows notification for a new workshop, a question or a card ready to test.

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

Open [Roadmap → Package](#roadmap/package). Choose **Codex** or **Claude Code** under **New sends** before requesting a build.

- **Next build** shows the changes since the last packaged commit. For older packages without a usable commit, Desk starts from the version change in `version.h`. A version note on an existing card does not count as a new change.
- **Downloads** keeps the ZIPs, package history and both test lists together.
- **Your PCs** shows installations, backups and connected devices. Installation is a separate action.
- **Launcher** manages the versions in Rogue Launcher.

In **Next build**, new checks and fixes start selected. Expand **Already packaged** to search older cards or choose **Include all**. Ticking a card changes the test lists only. All code in the build still ships. Check unfinished changes, commits without a card and uncommitted files before requesting a package.

**Testers** gives you editable player instructions. A manual edit replaces the generated list, even if you change the selection later. Choose **Use generated list** to rebuild it from the selected cards. For a list over 2,000 characters, attach the file on Discord. **Developer** keeps the full checks, results and technical details.

Enter a version and an optional note, then choose **Request package**. A final letter marks a tester build. The Desk saves both lists in `dist/`, marks selected reports for packaging and opens a chat with the chosen agent. Once the ZIPs are verified, the `packaged` command records the final lists and archives in **Downloads**. Use **Forget** to cancel an unbuilt request and return its reports to the previous status.

## Your PCs and Deck

Under **Your PCs**, check each device's version, DLL and adapter settings. The Desk also shows when RE5 is running and when Tailscale last saw an offline device.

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
