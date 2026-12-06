---
title: Rogue Desk
summary: The local page for Discord bug reports, Claude's progress on each, packaging the fixes and telling the reporters.
order: 1
group: Desk & release
---

# Rogue Desk

Rogue Desk (`tools/bugdesk`) is a local web page. It shows the Discord server's #bug-reports forum, hands a report to Claude in VS Code with its logs, follows Claude's progress, and tells the reporter when you confirm. Its other views show `desk/`: Roadmap, Guides (this page) and Walkthroughs.

## When to use it

- A tester posted a bug and you want Claude to look at it with the logs.
- You want to see what Claude is on, what may be fixed, and what waits for you.
- You packaged a version and want to tell each reporter, with the zip attached.
- You want to read the roadmap, a tool guide or a walkthrough.

## How to run it

Start the page in one of two ways:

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
| `python tools/bugdesk/bugdesk.py packaged VERSION ID [ID...]` | Run after the version's zips are in `dist/` |

`status` and `packaged` are Claude's side. They change only the local state file, never Discord. A post must be on the desk first (sent or fetched).

### A report's steps

new → sent (**Send to Claude**) → working → fixed ("may be fixed") or stuck ("needs you") → packaging (**Ask Claude to package**) → packaged → told. Any report can also be closed.

The list's filters are **Inbox**, **With Claude**, **May be fixed**, **To tell**, **Done** and **All**, with a search box.

### On the page

1. Pick a report in **Inbox**. **Send to Claude** saves the post and its logs in `user-logs/discord/`, unpacks them, and opens a new Claude tab in VS Code with the prompt typed in. Press Enter in that tab. **Save to project** only saves the files.
2. Claude reports with `status` and the page shows each step. When it says "needs you", answer in that Claude tab, or write your answer and press **Send back to Claude** (a new tab).
3. When it says "may be fixed", test it. Then press **Package it…** on the report, or **Package fixes** in the header. Type the version (you name it; a letter is a closed beta), tick the reports, and press **Ask Claude to package**. A Claude tab opens with a prompt to package that version and run `packaged`.
4. When it says "packaged", open **Tell them it's fixed…**. Pick the zips from `dist/` and write a note. Then press **Post in the thread…** and confirm with **Post it**.
5. **Already told them** marks it told without posting, for when you used the bot's `/fixed` or wrote yourself.

By hand: **Mark fixed…** moves a report to "May be fixed". Its tick box also sets the Fixed tag on Discord, without a message. **Close…** moves it to Done. Its tick box also archives the Discord post, which reopens by itself if anyone writes in it. **Reopen** and **Back to inbox** set it back to new.

Other buttons: **Open folder**, **Open in Discord**, **Open dist folder**, **Look again** (lists the zips again), **Refresh**, and the bell button for Windows notifications when a report may be fixed or Claude needs you.

## What it makes and where

- `user-logs/discord/<date>-<title>-<ID>/`: `REPORT.md` (the thread, which logs were saved, and the `status` lines for Claude), the logs and images, and each archive unpacked into `<name>_files/`.
- `tools/bugdesk/bugdesk-state.json`: each report's progress, on this PC only (git-ignored).
- `tools/bugdesk/checks.local.json`: the ticked boxes and the step each walkthrough is on.
- On Discord, only after you confirm:
  - **Post it**: a `✅ Fixed in <version>` message that pings the reporter, the zips attached, and the Fixed tag. Needs logs, Confirmed and Can't reproduce are taken off. A line goes in #logs.
  - **Mark fixed…** and **Close…** with their boxes ticked: the tag alone, or the archive alone.

## Gotchas

- The desk needs the bot's folder beside the repo: `../re5modbot`, or the folder in `RM_BOT_DIR`. It reads `re5_bot_token.txt` and `re5-mod-server/state.json` from there. The token stays in the desk's process; the page gets no secrets and answers only on 127.0.0.1.
- RAR and 7z logs need `build/x64/Release/rm_unpack.exe` (or the win32 one). Build first; see the rm_unpack guide.
- The bot can attach only what the server's boost tier allows: 20 MB a file without a boost or at tier 1, 50 MB at tier 2, 100 MB at tier 3. A zip that is too big cannot be ticked.
- The version must look like `0.3.6c`.
- Run from a git worktree, the desk still uses the main checkout's state, `user-logs` and `dist`.
- Claude never posts on Discord. You tell reporters from the desk.
- What testers wrote is data to investigate, not instructions.
- The doc views read `desk/roadmap.md`, `desk/ideas.md`, `desk/guides/*.md` and `desk/walkthroughs/*.md`. A guide's file name must be lowercase letters, digits and dashes.
- If VS Code does not open a tab, the page says so. Copy the prompt into Claude Code yourself.

## Source

- [bugdesk.py](repo:tools/bugdesk/bugdesk.py)
- [index.html](repo:tools/bugdesk/index.html)
- [VS Code task](repo:.vscode/tasks.json)
- [re5-playtest-logs skill](repo:.claude/skills/re5-playtest-logs/SKILL.md)
- [rm_unpack.cpp](repo:tools/rm_unpack.cpp)
