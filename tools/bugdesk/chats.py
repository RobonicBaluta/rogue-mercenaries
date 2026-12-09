"""Rogue Desk's chats: Claude Code runs on this PC and the page shows the conversation, so a card or a report handed to
Claude needs no VS Code tab and no Enter pressed there (the user's ask, 2026-12-08: "when sending stuff to claude it has
to show a chat there, on the web, so I don't need to connect to this pc to press enter on VS Code").

Each chat is one `claude -p --input-format stream-json --output-format stream-json --permission-prompt-tool stdio`
process in the repo. Its permission questions come to the page (Allow, Always in this chat, Deny; AskUserQuestion's
options), and the user's messages go back on its stdin. When the process is gone (the desk restarted, or it was ended),
the next message resumes the same session with --resume. The permission mode is the user's pick on the page; new chats
(a card's Send, a report's, New chat) start in Bypass, the user's ask of 2026-12-09. Kept in tools/bugdesk/chats/
(git-ignored): <id>.json the chat, <id>.jsonl its events.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import threading
import time
import uuid
from collections import deque
from pathlib import Path

MODES = {"default": "Ask me", "acceptEdits": "Accept edits", "plan": "Plan only", "bypassPermissions": "Bypass (no questions)"}
# What a new chat starts in (the user, 2026-12-09: "when creating cards, make it so permissions are 'bypass' by default").
DEFAULT_MODE = "bypassPermissions"
CLIP_INPUT = 4000
CLIP_OUTPUT = 6000
# What a Claude session running this desk sets for its children; a chat must not look like a nested session.
INHERITED = {"CLAUDECODE", "CLAUDE_PID", "CLAUDE_EFFORT", "CLAUDE_AGENT_SDK_VERSION", "MCP_CONNECTION_NONBLOCKING"}
KEEP_CLAUDE_CODE = {"CLAUDE_CODE_GIT_BASH_PATH", "CLAUDE_CODE_USE_POWERSHELL_TOOL", "CLAUDE_CODE_MAX_OUTPUT_TOKENS"}


def now_iso() -> str:
    return time.strftime("%Y-%m-%dT%H:%M:%S%z")


def claude_exe() -> str | None:
    """The CLI's own claude.exe (npm's claude.cmd is a cmd.exe wrapper around it), else what PATH has."""
    found = shutil.which("claude")
    if found:
        beside = Path(found).parent / "node_modules" / "@anthropic-ai" / "claude-code" / "bin" / "claude.exe"
        if beside.exists():
            return str(beside)
    return shutil.which("claude.exe") or found


def child_env() -> dict:
    env = {}
    for k, v in os.environ.items():
        if k in INHERITED or (k.startswith("CLAUDE_CODE_") and k not in KEEP_CLAUDE_CODE):
            continue
        env[k] = v
    # Claude Code turns the Artifact tool off in -p (SDK) sessions unless this is set ("sdk_default_off"), and workshops
    # are artifact pages with options and a store (the user, 2026-12-09: "when we ask to make a workshop we want an
    # artifact with options like the other ones we had"). VS Code's sessions have it on by default.
    env["CLAUDE_CODE_ARTIFACT"] = "1"
    return env


def clip(text: str, n: int) -> str:
    text = text or ""
    return text if len(text) <= n else text[:n] + f"\n… ({len(text) - n:,} more characters)"


def tool_summary(name: str, inp: dict) -> str:
    """One line for a tool call: what it runs or touches."""
    if not isinstance(inp, dict):
        return ""
    pick = {
        "Bash": "command", "PowerShell": "command", "Read": "file_path", "Write": "file_path", "Edit": "file_path",
        "NotebookEdit": "notebook_path", "Glob": "pattern", "Grep": "pattern", "WebFetch": "url", "WebSearch": "query",
        "Task": "description", "Agent": "description", "Skill": "skill",
    }.get(name)
    value = inp.get(pick) if pick else next((v for v in inp.values() if isinstance(v, str) and v.strip()), "")
    line = str(value or "").strip().splitlines()[0] if str(value or "").strip() else ""
    if name in ("Bash", "PowerShell") and inp.get("description"):
        line = f"{inp['description']}: {line}"
    return line[:240]


def result_text(content) -> str:
    if isinstance(content, str):
        return content
    parts = []
    for b in content or []:
        if isinstance(b, dict):
            if b.get("type") == "text":
                parts.append(b.get("text", ""))
            elif b.get("type") == "image":
                parts.append("[a picture]")
    return "\n".join(parts)


class Chat:
    def __init__(self, store: "Chats", meta: dict) -> None:
        self.store = store
        self.meta = meta
        self.events: list[dict] | None = None  # read from disk when first asked for
        self.proc: subprocess.Popen | None = None
        self.lock = threading.RLock()
        self.pending: dict[str, dict] = {}  # request_id -> the ask event
        self.running = False  # a turn is going
        self.stderr: deque[str] = deque(maxlen=40)

    # -- storage
    @property
    def id(self) -> str:
        return self.meta["id"]

    def _events(self) -> list[dict]:
        if self.events is None:
            self.events = []
            path = self.store.dir / f"{self.id}.jsonl"
            if path.exists():
                for line in path.read_text(encoding="utf-8").splitlines():
                    try:
                        self.events.append(json.loads(line))
                    except ValueError:
                        continue
        return self.events

    def _save_meta(self) -> None:
        path = self.store.dir / f"{self.id}.json"
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.meta, indent=1, ensure_ascii=False), encoding="utf-8")
        os.replace(tmp, path)

    def add(self, kind: str, **data) -> dict:
        with self.lock:
            events = self._events()
            ev = {"seq": (events[-1]["seq"] + 1) if events else 1, "k": kind, "at": now_iso(), **data}
            events.append(ev)
            with open(self.store.dir / f"{self.id}.jsonl", "a", encoding="utf-8") as f:
                f.write(json.dumps(ev, ensure_ascii=False) + "\n")
            self.meta["updated"] = ev["at"]
            if kind in ("text", "user"):
                self.meta["last"] = clip(data.get("text", ""), 200).replace("\n", " ")
            self._save_meta()
            return ev

    # -- what the page sees
    def status(self) -> str:
        if self.pending:
            return "asking"
        if self.running:
            return "running"
        return "idle" if self.alive() else "stopped"

    def alive(self) -> bool:
        return self.proc is not None and self.proc.poll() is None

    def public(self) -> dict:
        with self.lock:
            return {**self.meta, "status": self.status(), "asks": len(self.pending)}

    def since(self, after: int) -> dict:
        with self.lock:
            return {"chat": self.public(), "events": [e for e in self._events() if e["seq"] > after],
                    "pending": sorted(self.pending)}

    # -- the process
    def _write(self, obj: dict) -> None:
        if not self.alive():
            raise ChatError("Claude is not running in this chat")
        try:
            self.proc.stdin.write((json.dumps(obj) + "\n").encode("utf-8"))
            self.proc.stdin.flush()
        except OSError as e:
            raise ChatError(f"Claude's input closed: {e}") from None

    def _start(self) -> None:
        exe = claude_exe()
        if not exe:
            raise ChatError("The claude command was not found on this PC (npm install -g @anthropic-ai/claude-code)")
        cmd = [exe, "-p", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose",
               "--permission-prompt-tool", "stdio"]
        mode = self.meta.get("mode", "default")
        if mode != "default":
            cmd += ["--permission-mode", mode]
        if self.meta.get("session"):
            cmd += ["--resume", self.meta["session"]]
        self.stderr.clear()
        self.proc = subprocess.Popen(cmd, cwd=str(self.store.cwd), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, env=child_env(),
                                     creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        proc = self.proc
        threading.Thread(target=self._read, args=(proc,), daemon=True, name=f"chat-{self.id}").start()
        threading.Thread(target=self._read_err, args=(proc,), daemon=True).start()
        self._write({"type": "control_request", "request_id": "init-" + uuid.uuid4().hex[:8],
                     "request": {"subtype": "initialize", "hooks": None}})
        self.add("note", text=("Claude picked the conversation up again" if self.meta.get("session") else "Claude started")
                 + f" ({MODES.get(mode, mode)})")

    def _read_err(self, proc: subprocess.Popen) -> None:
        for raw in proc.stderr:
            line = raw.decode("utf-8", "replace").rstrip()
            if line:
                self.stderr.append(line)

    def _read(self, proc: subprocess.Popen) -> None:
        for raw in proc.stdout:
            line = raw.decode("utf-8", "replace").strip()
            if not line:
                continue
            try:
                msg = json.loads(line)
            except ValueError:
                continue
            try:
                self._handle(msg)
            except Exception as e:  # noqa: BLE001 - one odd message must not stop the chat
                self.add("note", text=f"The desk could not read one of Claude's messages: {type(e).__name__}: {e}")
        code = proc.wait()
        with self.lock:
            if proc is not self.proc:
                return
            was = self.running
            self.running = False
            dropped = list(self.pending)
            self.pending.clear()
            for rid in dropped:
                self.add("answer", rid=rid, allow=False, text="Claude stopped before an answer")
            if was or code not in (0, None):
                tail = "\n".join(list(self.stderr)[-8:])
                self.add("note", text=f"Claude stopped (exit {code})" + (f":\n{tail}" if tail else ""), error=bool(code))
            else:
                self.add("note", text="Claude's process ended: a new message picks the conversation up again")

    def _handle(self, msg: dict) -> None:
        t = msg.get("type")
        sub = bool(msg.get("parent_tool_use_id"))
        if t == "system" and msg.get("subtype") == "init":
            with self.lock:
                if msg.get("session_id") and msg["session_id"] != self.meta.get("session"):
                    self.meta["session"] = msg["session_id"]
                self.meta["model"] = msg.get("model") or self.meta.get("model", "")
                self._save_meta()
        elif t == "system" and msg.get("subtype") == "compact_boundary":
            self.add("note", text="Claude compacted the conversation (older turns summarized)")
        elif t == "assistant":
            for b in (msg.get("message") or {}).get("content") or []:
                if b.get("type") == "text" and b.get("text", "").strip():
                    self.add("text", text=b["text"], sub=sub)
                elif b.get("type") == "tool_use":
                    inp = b.get("input") or {}
                    self.add("tool", tid=b.get("id", ""), name=b.get("name", ""), summary=tool_summary(b.get("name", ""), inp),
                             detail=clip(json.dumps(inp, indent=1, ensure_ascii=False), CLIP_INPUT), sub=sub)
        elif t == "user":
            content = (msg.get("message") or {}).get("content")
            if isinstance(content, list):
                for b in content:
                    if isinstance(b, dict) and b.get("type") == "tool_result":
                        self.add("out", tid=b.get("tool_use_id", ""), text=clip(result_text(b.get("content")), CLIP_OUTPUT),
                                 error=bool(b.get("is_error")), sub=sub)
        elif t == "result":
            with self.lock:
                self.running = False
                if msg.get("session_id"):
                    self.meta["session"] = msg["session_id"]
            self.add("done", ok=not msg.get("is_error"), how=msg.get("subtype", ""), turns=msg.get("num_turns"),
                     ms=msg.get("duration_ms"), text=clip(msg.get("result") or "", 600) if msg.get("is_error") else "")
            self.store.notify(self, "done")
        elif t == "control_request":
            req = msg.get("request") or {}
            rid = msg.get("request_id", "")
            if req.get("subtype") == "can_use_tool":
                self._ask(rid, req)
            else:
                self._write({"type": "control_response", "response": {"subtype": "error", "request_id": rid,
                                                                      "error": f"Rogue Desk does not handle {req.get('subtype')}"}})
        elif t == "control_response":
            resp = msg.get("response") or {}
            if resp.get("subtype") == "error":
                self.add("note", text=f"Claude refused a desk request: {resp.get('error', '')}", error=True)

    def _ask(self, rid: str, req: dict) -> None:
        name = req.get("tool_name", "")
        inp = req.get("input") or {}
        with self.lock:
            if name in self.meta.get("allow_tools", []) and name != "AskUserQuestion":
                self._answer_raw(rid, {"behavior": "allow", "updatedInput": inp})
                return
            ev = self.add("ask", rid=rid, name=name, summary=tool_summary(name, inp) or req.get("description", ""),
                          detail=clip(json.dumps(inp, indent=1, ensure_ascii=False), CLIP_INPUT),
                          questions=inp.get("questions") if name == "AskUserQuestion" else None,
                          plan=inp.get("plan") if name == "ExitPlanMode" else None,
                          edits=any(s.get("type") == "setMode" and s.get("mode") == "acceptEdits"
                                    for s in req.get("permission_suggestions") or [] if isinstance(s, dict)))
            self.pending[rid] = {**ev, "input": inp}
        self.store.notify(self, "ask")

    def _answer_raw(self, rid: str, response: dict) -> None:
        self._write({"type": "control_response", "response": {"subtype": "success", "request_id": rid, "response": response}})

    # -- the user's side
    def send(self, text: str) -> None:
        text = (text or "").strip()
        if not text:
            raise ChatError("write something first")
        with self.lock:
            if not self.alive():
                self._start()
            self._write({"type": "user", "message": {"role": "user", "content": text}, "parent_tool_use_id": None,
                         "session_id": self.meta.get("session") or "default"})
            self.running = True
            self.add("user", text=text)

    def answer(self, rid: str, allow: bool, always: bool = False, edits: bool = False, answers: dict | None = None,
               text: str = "") -> None:
        with self.lock:
            ask = self.pending.pop(rid, None)
            if not ask:
                raise ChatError("that question was already answered or Claude stopped")
            inp = ask["input"]
            if allow:
                if ask["name"] == "AskUserQuestion":
                    picked = {str(k): str(v) for k, v in (answers or {}).items() if str(v).strip()}
                    inp = {**inp, "answers": picked}
                    said = "; ".join(f"{k} → {v}" for k, v in picked.items())
                else:
                    said = "Allowed"
                response = {"behavior": "allow", "updatedInput": inp}
                if edits:
                    response["updatedPermissions"] = [{"type": "setMode", "mode": "acceptEdits", "destination": "session"}]
                    self.meta["mode"] = "acceptEdits"
                    said = "Allowed, and edits are accepted for the rest of this chat"
                elif always:
                    tools = self.meta.setdefault("allow_tools", [])
                    if ask["name"] not in tools:
                        tools.append(ask["name"])
                    said = f"Allowed, and every {ask['name']} in this chat"
            else:
                response = {"behavior": "deny", "message": ("The user said no: " + text) if text.strip() else "The user said no"}
                said = "Denied" + (f": {text.strip()}" if text.strip() else "")
            try:
                self._answer_raw(rid, response)
            except ChatError:
                self.add("answer", rid=rid, allow=False, text="Claude stopped before the answer")
                raise
            self.add("answer", rid=rid, allow=allow, text=said)

    def set_mode(self, mode: str) -> None:
        if mode not in MODES:
            raise ChatError("unknown mode")
        with self.lock:
            self.meta["mode"] = mode
            if self.alive():
                self._write({"type": "control_request", "request_id": "mode-" + uuid.uuid4().hex[:8],
                             "request": {"subtype": "set_permission_mode", "mode": mode}})
            self.add("note", text=f"Permission mode: {MODES[mode]}")

    def interrupt(self) -> None:
        with self.lock:
            if not self.alive() or not self.running:
                raise ChatError("Claude is not working on anything")
            self._write({"type": "control_request", "request_id": "stop-" + uuid.uuid4().hex[:8], "request": {"subtype": "interrupt"}})
            self.add("note", text="You stopped Claude")

    def end(self) -> None:
        with self.lock:
            proc = self.proc
            if proc is None or proc.poll() is not None:
                raise ChatError("Claude is not running in this chat")
        try:
            proc.stdin.close()  # the CLI ends its session cleanly on end of input
            proc.wait(15)
        except (OSError, subprocess.TimeoutExpired):
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)], capture_output=True,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


class ChatError(Exception):
    pass


class Chats:
    def __init__(self, folder: Path, cwd: Path) -> None:
        self.dir = folder
        self.cwd = cwd
        self.dir.mkdir(parents=True, exist_ok=True)
        self.lock = threading.Lock()
        self.chats: dict[str, Chat] = {}
        self.listeners: list = []
        for path in self.dir.glob("*.json"):
            try:
                meta = json.loads(path.read_text(encoding="utf-8"))
                self.chats[meta["id"]] = Chat(self, meta)
            except (OSError, ValueError, KeyError):
                continue

    @staticmethod
    def available() -> bool:
        return claude_exe() is not None

    def notify(self, chat: Chat, what: str) -> None:
        for fn in list(self.listeners):
            try:
                fn(chat, what)
            except Exception:  # noqa: BLE001
                pass

    def get(self, chat_id: str) -> Chat:
        chat = self.chats.get(chat_id)
        if not chat:
            raise ChatError("no such chat")
        return chat

    def list(self) -> list[dict]:
        with self.lock:
            chats = list(self.chats.values())
        out = [c.public() for c in chats]
        out.sort(key=lambda m: m.get("updated", ""), reverse=True)
        return out

    def for_ref(self, ref: dict | None) -> Chat | None:
        if not ref:
            return None
        found = [c for c in self.chats.values() if c.meta.get("ref") == ref]
        return max(found, key=lambda c: c.meta.get("updated", "")) if found else None

    def new(self, title: str, ref: dict | None = None, mode: str = DEFAULT_MODE) -> Chat:
        stamp = time.strftime("%Y%m%d-%H%M%S")
        cid = f"{stamp}-{re.sub(r'[^a-z0-9]+', '-', (title or 'chat').lower()).strip('-')[:40] or 'chat'}"
        with self.lock:
            while cid in self.chats:
                cid += "-x"
            chat = Chat(self, {"id": cid, "title": (title or "Chat")[:140], "ref": ref, "created": now_iso(),
                               "updated": now_iso(), "mode": mode if mode in MODES else DEFAULT_MODE, "session": "",
                               "allow_tools": [], "last": ""})
            chat._save_meta()
            self.chats[cid] = chat
        return chat

    def hand_over(self, prompt: str, title: str, ref: dict | None) -> Chat:
        """A Send button: the card's or report's own chat goes on (Claude keeps what it learned), else a new one."""
        chat = self.for_ref(ref) or self.new(title, ref)
        if chat.meta.get("title") != title and title:
            chat.meta["title"] = title[:140]
        chat.send(prompt)
        return chat
