#!/usr/bin/env python3
"""
buddy.py — local coding buddy backed by Ollama (qwen3.8:27b)
Gives the LLM file & shell tools so it can work on your code directly.
"""

import json
import subprocess
import argparse
import sys
import textwrap
import urllib.request
from pathlib import Path

# ── defaults ───────────────────────────────────────────────────────────
OLLAMA_URL = "http://localhost:11434/api/chat"
MODEL = "qwen3.8:27b"
WORKDIR = Path.cwd()
MAX_FILE_BYTES = 80000
MAX_TOOL_OUTPUT = 12000

# ── helpers ────────────────────────────────────────────────────────────

def truncate(s, n=MAX_TOOL_OUTPUT):
    if len(s) <= n:
        return s
    return s[: n // 2] + "\n...[truncated]...\n" + s[-(n // 2):]


def safe_path(rel):
    p = (WORKDIR / rel).resolve()
    if not p.is_relative_to(WORKDIR.resolve()):
        raise PermissionError("Path escapes workspace: " + rel)
    return p

# ── tools the LLM can call ─────────────────────────────────────────────

def tool_list_files(args):
    lines = []
    for f in WORKDIR.rglob("*"):
        if f.is_file():
            lines.append(str(f.relative_to(WORKDIR)))
    return "\n".join(sorted(lines)[:500])


def tool_read_file(args):
    return truncate(safe_path(args["path"]).read_text(errors="replace"))


def tool_write_file(args):
    p = safe_path(args["path"])
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(args["content"])
    return "ok"


def tool_search_files(args):
    r = subprocess.run(
        ["grep", "-rn", "--color=never", args["pattern"], "."],
        capture_output=True, encoding="utf-8", errors="replace", cwd=WORKDIR,
    )
    return truncate(r.stdout or "(no matches)")


def tool_run_command(args):
    r = subprocess.run(
        args["command"], shell=True,
        capture_output=True, encoding="utf-8", errors="replace", cwd=WORKDIR, timeout=60,
    )
    out = r.stdout
    if r.stderr:
        out += "\n[stderr]\n" + r.stderr
    return truncate(out)


TOOL_IMPLS = {
    "list_files": tool_list_files,
    "read_file": tool_read_file,
    "write_file": tool_write_file,
    "search_files": tool_search_files,
    "run_command": tool_run_command,
}

TOOL_SCHEMAS = [
    {
        "type": "function",
        "function": {
            "name": "list_files",
            "description": "List all files in the workspace (recursive, max 500).",
            "parameters": {"type": "object", "properties": {}, "required": []},
        },
    },
    {
        "type": "function",
        "function": {
            "name": "read_file",
            "description": "Read a file full contents.",
            "parameters": {
                "type": "object",
                "properties": {
                    "path": {
                        "type": "string",
                        "description": "Relative path from workspace root",
                    },
                },
                "required": ["path"],
            },
        },
    },
    {
        "type": "function",
        "function": {
            "name": "write_file",
            "description": "Create or overwrite a file with the given content.",
            "parameters": {
                "type": "object",
                "properties": {
                    "path": {"type": "string"},
                    "content": {"type": "string"},
                },
                "required": ["path", "content"],
            },
        },
    },
    {
        "type": "function",
        "function": {
            "name": "search_files",
            "description": "grep -rn a pattern across all files in the workspace.",
            "parameters": {
                "type": "object",
                "properties": {
                    "pattern": {"type": "string"},
                },
                "required": ["pattern"],
            },
        },
    },
    {
        "type": "function",
        "function": {
            "name": "run_command",
            "description": "Run a shell command in the workspace (pytest, git, node, etc.).",
            "parameters": {
                "type": "object",
                "properties": {
                    "command": {"type": "string"},
                },
                "required": ["command"],
            },
        },
    },
]

# ── system prompt ──────────────────────────────────────────────────────

SYSTEM_PROMPT = textwrap.dedent(
    """\
    You are a local coding buddy working inside the directory:
    """
    + str(WORKDIR)
    + """

    You have tools: list_files, read_file, write_file, search_files, run_command.
    USE THEM. Do not just describe code. Actually read the files, write the
    changes, and run tests. Be concise. When you modify a file, show only the
    diff you made, not the whole file.

    Workflow for every request:
    1. list_files or search_files to understand the codebase
    2. read_file on the relevant files
    3. Make changes with write_file
    4. run_command to verify (tests, lint, etc.)
    5. Summarise what you did in 5 bullets or fewer
    """
)

# ── Ollama call ────────────────────────────────────────────────────────

def call_ollama(messages, tools=None):
    payload = {
        "model": MODEL,
        "messages": messages,
        "stream": False,
    }
    if tools:
        payload["tools"] = tools
    req = urllib.request.Request(
        OLLAMA_URL,
        data=json.dumps(payload).encode(),
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=120) as r:
        return json.loads(r.read())["message"]

# ── chat loop with tool-calling ────────────────────────────────────────

def chat_loop(user_prompt, history):
    history.append({"role": "user", "content": user_prompt})
    max_rounds = 10

    for _ in range(max_rounds):
        msg = call_ollama(history, tools=TOOL_SCHEMAS)
        history.append(msg)

        tool_calls = msg.get("tool_calls") or []
        if not tool_calls:
            return msg.get("content", "")

        for tc in tool_calls:
            fn = tc["function"]["name"]
            raw = tc["function"]["arguments"]
            args = raw if isinstance(raw, dict) else json.loads(raw)

            print("\033[36m  >> " + fn + "(" + str(args) + ")\033[0m",
                  file=sys.stderr)
            try:
                result = TOOL_IMPLS[fn](args)
            except Exception as e:
                result = "ERROR: " + str(e)
            history.append({"role": "tool", "content": result, "name": fn})

    return "(max tool rounds reached, answer may be incomplete)"

# ── CLI ────────────────────────────────────────────────────────────────

def main():
    global WORKDIR, MODEL

    ap = argparse.ArgumentParser(description="Local coding buddy (qwen3.8:27b)")
    ap.add_argument("prompt", nargs="?",
                    help="One-shot prompt, or omit for REPL")
    ap.add_argument("-d", "--dir", default=None,
                    help="Workspace dir (default: cwd)")
    ap.add_argument("-m", "--model", default=MODEL,
                    help="Ollama model name")
    args = ap.parse_args()

    if args.dir:
        WORKDIR = Path(args.dir).resolve()
    MODEL = args.model

    if args.prompt:
        answer = chat_loop(args.prompt,
                           [{"role": "system", "content": SYSTEM_PROMPT}])
        print(answer)
        return

    print("Buddy ready in " + str(WORKDIR) + "  (model: " + MODEL + ")")
    print("Type a prompt, or 'exit' to quit.\n")
    history = [{"role": "system", "content": SYSTEM_PROMPT}]
    while True:
        try:
            prompt = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            break
        if prompt in ("exit", "quit", "q"):
            break
        if not prompt:
            continue
        answer = chat_loop(prompt, history)
        print("\n" + answer + "\n")


if __name__ == "__main__":
    main()
