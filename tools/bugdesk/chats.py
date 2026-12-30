"""Rogue Desk's Claude Code and Codex chats.

Claude runs as a `claude -p` stream-json process. Codex runs as an app-server JSON-RPC process so the desk can stream its
tool activity and answer command, file-change and user-input requests. Both providers keep their own session id and event
log; stopping the desk only ends the process, and the next message resumes that provider's conversation. Chat metadata
and logs live in the git-ignored tools/bugdesk/chats/ directory.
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
PROVIDERS = {"claude": "Claude Code", "codex": "Codex"}


def codex_exe() -> str | None:
    """The Codex CLI used by Rogue Desk's app-server conversations."""
    found = shutil.which("codex.exe") or shutil.which("codex")
    if found or os.name != "nt":
        return found
    # The logon task doesn't inherit VS Code's extension PATH. Prefer the latest installed binary.
    extensions = Path.home() / ".vscode" / "extensions"
    binaries = extensions.glob("openai.chatgpt-*-win32-*/bin/windows-*/codex.exe")
    latest = max((path for path in binaries if path.is_file()), key=lambda path: path.stat().st_mtime, default=None)
    return str(latest) if latest else None


def provider_exe(provider: str) -> str | None:
    return claude_exe() if provider == "claude" else codex_exe() if provider == "codex" else None


def agent_name() -> str:
    """The desk CLI inherits this from the provider process when it reports card or bug progress."""
    value = os.environ.get("BUGDESK_AGENT", "claude").strip().lower()
    return value if value in PROVIDERS else "claude"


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
    env["BUGDESK_AGENT"] = "claude"
    return env


def codex_child_env() -> dict:
    env = os.environ.copy()
    for key in INHERITED:
        env.pop(key, None)
    env["BUGDESK_AGENT"] = "codex"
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
        self.meta.setdefault("provider", "claude")
        self.events: list[dict] | None = None  # read from disk when first asked for
        self.proc: subprocess.Popen | None = None
        self.lock = threading.RLock()
        self.pending: dict[str, dict] = {}  # request_id -> the ask event
        self.running = False  # a turn is going
        self.stderr: deque[str] = deque(maxlen=40)
        self.rpc_lock = threading.Lock()
        self.rpc_write_lock = threading.Lock()
        self.rpc_waiters: dict[int, dict] = {}
        self.rpc_seq = 0
        self.codex_turn = ""
        self.codex_streams: dict[str, str] = {}
        self.codex_outputs: dict[str, str] = {}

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
            raise ChatError(f"{PROVIDERS.get(self.meta.get('provider', 'claude'), 'Agent')} is not running in this chat")
        try:
            self.proc.stdin.write((json.dumps(obj) + "\n").encode("utf-8"))
            self.proc.stdin.flush()
        except OSError as e:
            raise ChatError(f"Claude's input closed: {e}") from None

    def _start(self) -> None:
        if self.meta.get("provider", "claude") == "codex":
            self._start_codex()
            return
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

    def _codex_policy(self) -> tuple[str, str, dict]:
        mode = self.meta.get("mode", DEFAULT_MODE)
        if mode == "bypassPermissions":
            return "never", "danger-full-access", {"type": "dangerFullAccess"}
        if mode == "acceptEdits":
            return "on-request", "workspace-write", {"type": "workspaceWrite", "writableRoots": [str(self.store.cwd)], "networkAccess": False}
        if mode == "plan":
            return "never", "read-only", {"type": "readOnly", "networkAccess": False}
        return "on-request", "read-only", {"type": "readOnly", "networkAccess": False}

    def _rpc_write(self, obj: dict) -> None:
        if not self.alive():
            raise ChatError("Codex is not running in this chat")
        try:
            with self.rpc_write_lock:
                self.proc.stdin.write((json.dumps(obj, ensure_ascii=False) + "\n").encode("utf-8"))
                self.proc.stdin.flush()
        except OSError as e:
            raise ChatError(f"Codex's input closed: {e}") from None

    def _rpc_notify(self, method: str, params: dict | None = None) -> None:
        self._rpc_write({"method": method, "params": params or {}})

    def _rpc(self, method: str, params: dict, timeout: float = 40.0) -> dict:
        with self.rpc_lock:
            self.rpc_seq += 1
            rid = self.rpc_seq
            waiter = {"event": threading.Event(), "response": None}
            self.rpc_waiters[rid] = waiter
        try:
            self._rpc_write({"id": rid, "method": method, "params": params})
            if not waiter["event"].wait(timeout):
                raise ChatError(f"Codex did not answer {method} within {timeout:g} seconds")
            response = waiter["response"] or {}
            if response.get("error"):
                error = response["error"]
                raise ChatError(f"Codex {method}: {error.get('message') or error}")
            return response.get("result") or {}
        finally:
            with self.rpc_lock:
                self.rpc_waiters.pop(rid, None)

    def _start_codex(self) -> None:
        exe = codex_exe()
        if not exe:
            raise ChatError("The codex command was not found on this PC")
        self.stderr.clear()
        self.codex_streams.clear()
        self.codex_outputs.clear()
        self.proc = subprocess.Popen([exe, "app-server", "--stdio"], cwd=str(self.store.cwd), stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=codex_child_env(),
                                     creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        proc = self.proc
        threading.Thread(target=self._read_codex, args=(proc,), daemon=True, name=f"codex-chat-{self.id}").start()
        threading.Thread(target=self._read_err, args=(proc,), daemon=True).start()
        resumed = bool(self.meta.get("session"))
        try:
            self._rpc("initialize", {"clientInfo": {"name": "rogue_desk", "title": "Rogue Desk", "version": "1"},
                                     "capabilities": {"experimentalApi": True}})
            self._rpc_notify("initialized")
            approval, sandbox, _ = self._codex_policy()
            if resumed:
                thread = self._rpc("thread/resume", {"threadId": self.meta["session"], "cwd": str(self.store.cwd),
                                                      "approvalPolicy": approval, "sandbox": sandbox})
            else:
                thread = self._rpc("thread/start", {"cwd": str(self.store.cwd), "approvalPolicy": approval,
                                                     "sandbox": sandbox, "ephemeral": False})
            obj = thread.get("thread") or {}
            if obj.get("id"):
                self.meta["session"] = obj["id"]
            self.meta["model"] = obj.get("model") or self.meta.get("model", "")
            self._save_meta()
            mode = self.meta.get("mode", DEFAULT_MODE)
            self.add("note", text=("Codex picked the conversation up again" if resumed else "Codex started")
                     + f" ({MODES.get(mode, mode)})")
        except Exception:
            proc = self.proc
            if proc and proc.poll() is None:
                proc.kill()
            self.proc = None
            raise

    def _read_codex(self, proc: subprocess.Popen) -> None:
        for raw in proc.stdout:
            line = raw.decode("utf-8", "replace").strip()
            if not line:
                continue
            try:
                msg = json.loads(line)
            except ValueError:
                continue
            if "id" in msg and not msg.get("method"):
                rid = msg.get("id")
                if isinstance(rid, int):
                    with self.rpc_lock:
                        waiter = self.rpc_waiters.get(rid)
                        if waiter:
                            waiter["response"] = msg
                            waiter["event"].set()
                continue
            if "method" in msg and "id" in msg:
                self._codex_request(msg)
            elif msg.get("method"):
                self._codex_notification(msg["method"], msg.get("params") or {})
        code = proc.wait()
        with self.rpc_lock:
            waiters = list(self.rpc_waiters.values())
            for waiter in waiters:
                waiter["response"] = {"error": {"message": "Codex app-server ended"}}
                waiter["event"].set()
        with self.lock:
            if proc is not self.proc:
                return
            was = self.running
            self.running = False
            dropped = list(self.pending)
            self.pending.clear()
            for rid in dropped:
                self.add("answer", rid=rid, allow=False, text="Codex stopped before an answer")
            if was or code not in (0, None):
                tail = "\n".join(list(self.stderr)[-8:])
                self.add("note", text=f"Codex stopped (exit {code})" + (f":\n{tail}" if tail else ""), error=bool(code))
            else:
                self.add("note", text="Codex's process ended: a new message picks the conversation up again")

    def _codex_request(self, msg: dict) -> None:
        method, inp, raw_id = msg.get("method", ""), msg.get("params") or {}, msg.get("id")
        rid = str(raw_id)
        if method == "item/tool/requestUserInput":
            name = "AskUserQuestion"
            questions = [{"id": q.get("id", ""), "header": q.get("header", ""), "question": q.get("question", ""),
                          "options": q.get("options") or []} for q in inp.get("questions") or []]
            summary = "Codex asks you"
        elif method == "item/commandExecution/requestApproval":
            name = "Command"
            questions = None
            summary = inp.get("reason") or inp.get("command") or "Codex wants to run a command"
        elif method == "item/fileChange/requestApproval":
            name = "File changes"
            questions = None
            summary = inp.get("reason") or inp.get("grantRoot") or "Codex wants to change files"
        elif method == "item/permissions/requestApproval":
            name = "Permissions"
            questions = None
            summary = inp.get("reason") or "Codex wants additional permissions"
        elif method == "mcpServer/elicitation/request":
            self._rpc_write({"id": raw_id, "result": {"action": "decline", "content": None}})
            self.add("note", text=f"Codex's {inp.get('serverName') or 'MCP server'} request needs a form the desk does not support yet")
            return
        else:
            self._rpc_write({"id": raw_id, "result": {"decision": "decline"}})
            return
        with self.lock:
            ev = self.add("ask", rid=rid, name=name, summary=str(summary or tool_summary(name, inp)),
                          detail=clip(json.dumps(inp, indent=1, ensure_ascii=False), CLIP_INPUT),
                          questions=questions, provider="codex", codex_method=method)
            self.pending[rid] = {**ev, "input": inp, "codex_method": method, "rpc_id": raw_id}
        self.store.notify(self, "ask")

    def _codex_notification(self, method: str, params: dict) -> None:
        if method == "turn/started":
            turn = params.get("turn") or {}
            self.codex_turn = turn.get("id", "")
            return
        if method == "item/started":
            item = params.get("item") or {}
            kind = item.get("type", "")
            tid = item.get("id", params.get("itemId", ""))
            if not tid:
                return
            names = {"commandExecution": "Command", "fileChange": "File changes", "mcpToolCall": "MCP tool",
                     "webSearch": "Web search", "imageView": "Image view", "dynamicToolCall": "Tool"}
            name = names.get(kind)
            if not name:
                return
            summary = item.get("command") or item.get("tool") or item.get("query") or item.get("server") or item.get("reason") or ""
            self.add("tool", tid=tid, name=name, summary=str(summary)[:240],
                     detail=clip(json.dumps(item, indent=1, ensure_ascii=False), CLIP_INPUT), sub=False, provider="codex")
            return
        if method == "item/commandExecution/outputDelta":
            item_id = str(params.get("itemId") or "")
            delta = str(params.get("delta") or "")
            if item_id and delta:
                self.codex_outputs[item_id] = self.codex_outputs.get(item_id, "") + delta
            return
        if method == "item/agentMessage/delta":
            item_id = str(params.get("itemId") or "")
            delta = str(params.get("delta") or "")
            if item_id and delta:
                self.codex_streams[item_id] = self.codex_streams.get(item_id, "") + delta
            return
        if method == "item/completed":
            item = params.get("item") or {}
            kind, tid = item.get("type", ""), str(item.get("id", params.get("itemId", "")))
            if kind == "agentMessage":
                message = item.get("text") or self.codex_streams.get(tid, "")
                if message.strip():
                    self.add("text", text=message, sub=False, provider="codex")
                self.codex_streams.pop(tid, None)
            elif kind in ("commandExecution", "fileChange", "mcpToolCall", "webSearch", "imageView", "dynamicToolCall"):
                output = self.codex_outputs.pop(tid, "")
                status = str(item.get("status") or "completed")
                if not output:
                    output = item.get("aggregatedOutput") or item.get("output") or item.get("reason") or status
                self.add("out", tid=tid, text=clip(str(output), CLIP_OUTPUT), error=status not in ("completed", "inProgress"),
                         sub=False, provider="codex")
            return
        if method == "turn/completed":
            turn = params.get("turn") or {}
            status = str(turn.get("status") or "completed")
            err = turn.get("error") or {}
            with self.lock:
                self.running = False
                self.codex_turn = ""
            self.add("done", ok=status == "completed", how=status, text=clip(err.get("message") or str(err), 600) if status != "completed" else "")
            self.store.notify(self, "done")
            return
        if method == "error":
            err = params.get("error") or {}
            self.add("note", text=f"Codex error: {err.get('message') or err}", error=True)
        elif method in ("thread/compacted", "contextCompaction"):
            self.add("note", text="Codex compacted the conversation (older turns summarized)")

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
        if self.meta.get("provider", "claude") == "codex":
            with self.lock:
                if self.running:
                    raise ChatError("Codex is already working on this chat")
                if not self.alive():
                    self._start()
                self.running = True
                self.add("user", text=text)
                approval, _, sandbox_policy = self._codex_policy()
                thread_id = self.meta.get("session", "")
            try:
                result = self._rpc("turn/start", {"threadId": thread_id,
                                                   "input": [{"type": "text", "text": text}],
                                                   "cwd": str(self.store.cwd), "approvalPolicy": approval,
                                                   "sandboxPolicy": sandbox_policy})
                with self.lock:
                    self.codex_turn = ((result.get("turn") or {}).get("id") or self.codex_turn)
            except Exception:
                with self.lock:
                    self.running = False
                raise
            return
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
                raise ChatError("that question was already answered or the agent stopped")
            if ask.get("provider") == "codex":
                self._answer_codex(ask, allow, always, answers or {}, text)
                return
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

    def _answer_codex(self, ask: dict, allow: bool, always: bool, answers: dict, text: str) -> None:
        method, inp = ask.get("codex_method", ""), ask.get("input") or {}
        if method == "item/tool/requestUserInput":
            picked = {str(k): str(v) for k, v in answers.items() if str(v).strip()}
            by_id = {}
            for q in inp.get("questions") or []:
                value = picked.get(q.get("question", ""), picked.get(q.get("id", ""), ""))
                if value:
                    by_id[q.get("id", q.get("question", ""))] = value
            response = {"answers": by_id if allow else {}}
            said = "; ".join(f"{k} → {v}" for k, v in by_id.items()) if allow else "Skipped"
        elif method in ("item/commandExecution/requestApproval", "item/fileChange/requestApproval"):
            decision = "acceptForSession" if allow and always else "accept" if allow else "decline"
            response = {"decision": decision}
            said = ("Allowed for this session" if decision == "acceptForSession" else "Allowed") if allow else "Denied" + (f": {text.strip()}" if text.strip() else "")
        elif method == "item/permissions/requestApproval":
            response = {"permissions": (inp.get("permissions") or {}) if allow else {}, "scope": "session" if always else "turn"}
            said = "Allowed for this session" if allow and always else "Allowed" if allow else "Denied"
        else:
            response = {"decision": "decline"}
            said = "Denied"
        try:
            self._rpc_write({"id": ask.get("rpc_id"), "result": response})
        except ChatError:
            self.add("answer", rid=str(ask.get("rid", "")), allow=False, text="Codex stopped before the answer")
            raise
        self.add("answer", rid=str(ask.get("rid", "")), allow=allow, text=said)

    def set_mode(self, mode: str) -> None:
        if mode not in MODES:
            raise ChatError("unknown mode")
        with self.lock:
            self.meta["mode"] = mode
            if self.alive() and self.meta.get("provider", "claude") == "claude":
                self._write({"type": "control_request", "request_id": "mode-" + uuid.uuid4().hex[:8],
                             "request": {"subtype": "set_permission_mode", "mode": mode}})
            self.add("note", text=f"Permission mode for the next turn: {MODES[mode]}" if self.meta.get("provider") == "codex"
                     else f"Permission mode: {MODES[mode]}")

    def interrupt(self) -> None:
        if self.meta.get("provider") == "codex":
            with self.lock:
                if not self.alive() or not self.running:
                    raise ChatError("Codex is not working on anything")
                turn_id = self.codex_turn
                thread_id = self.meta.get("session", "")
            if not turn_id:
                raise ChatError("Codex has not started a turn yet")
            self._rpc("turn/interrupt", {"threadId": thread_id, "turnId": turn_id}, timeout=8)
            self.add("note", text="You stopped Codex")
            return
        with self.lock:
            if not self.alive() or not self.running:
                raise ChatError(f"{PROVIDERS.get(self.meta.get('provider', 'claude'), 'Agent')} is not working on anything")
            self._write({"type": "control_request", "request_id": "stop-" + uuid.uuid4().hex[:8], "request": {"subtype": "interrupt"}})
            self.add("note", text="You stopped Claude")

    def end(self) -> None:
        with self.lock:
            proc = self.proc
            if proc is None or proc.poll() is not None:
                raise ChatError(f"{PROVIDERS.get(self.meta.get('provider', 'claude'), 'Agent')} is not running in this chat")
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
        self.settings_path = self.dir / "settings.json"
        self.lock = threading.Lock()
        self.chats: dict[str, Chat] = {}
        self.listeners: list = []
        try:
            settings = json.loads(self.settings_path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            settings = {}
        saved = settings.get("default_provider")
        self.default_provider = saved if saved in PROVIDERS else ("codex" if codex_exe() else "claude")
        for path in self.dir.glob("*.json"):
            try:
                meta = json.loads(path.read_text(encoding="utf-8"))
                self.chats[meta["id"]] = Chat(self, meta)
            except (OSError, ValueError, KeyError):
                continue

    @staticmethod
    def available(provider: str | None = None):
        if provider:
            return provider in PROVIDERS and provider_exe(provider) is not None
        return {key: provider_exe(key) is not None for key in PROVIDERS}

    def set_provider(self, provider: str) -> None:
        if provider not in PROVIDERS:
            raise ChatError("choose Claude Code or Codex")
        if provider_exe(provider) is None:
            raise ChatError(f"{PROVIDERS[provider]} is not installed on this PC")
        with self.lock:
            tmp = self.settings_path.with_suffix(".tmp")
            tmp.write_text(json.dumps({"default_provider": provider}, indent=1), encoding="utf-8")
            os.replace(tmp, self.settings_path)
            self.default_provider = provider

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

    def for_ref(self, ref: dict | None, provider: str | None = None) -> Chat | None:
        if not ref:
            return None
        provider = provider or self.default_provider
        with self.lock:
            found = [c for c in self.chats.values() if c.meta.get("ref") == ref and c.meta.get("provider", "claude") == provider]
        return max(found, key=lambda c: c.meta.get("updated", "")) if found else None

    def new(self, title: str, ref: dict | None = None, mode: str = DEFAULT_MODE, provider: str | None = None) -> Chat:
        provider = provider or self.default_provider
        if provider not in PROVIDERS or provider_exe(provider) is None:
            raise ChatError(f"{PROVIDERS.get(provider, 'That agent')} is not installed on this PC")
        stamp = time.strftime("%Y%m%d-%H%M%S")
        cid = f"{stamp}-{re.sub(r'[^a-z0-9]+', '-', (title or 'chat').lower()).strip('-')[:40] or 'chat'}"
        with self.lock:
            while cid in self.chats:
                cid += "-x"
            chat = Chat(self, {"id": cid, "title": (title or "Chat")[:140], "ref": ref, "created": now_iso(),
                               "updated": now_iso(), "mode": mode if mode in MODES else DEFAULT_MODE, "provider": provider, "session": "",
                               "allow_tools": [], "last": ""})
            chat._save_meta()
            self.chats[cid] = chat
        return chat

    def hand_over(self, prompt: str, title: str, ref: dict | None, provider: str | None = None) -> Chat:
        """A Send button resumes its provider's card chat, or creates that provider's first chat for the reference."""
        provider = provider or self.default_provider
        chat = self.for_ref(ref, provider) or self.new(title, ref, provider=provider)
        if chat.meta.get("title") != title and title:
            chat.meta["title"] = title[:140]
        chat.send(prompt)
        return chat
