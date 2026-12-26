"""The sub-agents of the open sessions: what each one is for, what it is doing and what it has used.

Claude Code writes every sub-agent next to its session:

    ~/.claude/projects/<project>/<session>/subagents/agent-<id>.meta.json   type, task, model, finished
    ~/.claude/projects/<project>/<session>/subagents/agent-<id>.jsonl       its own transcript, with usage

The transcript repeats the same reply once per block (up to ten times), so usage is counted once
per message id. Files are read incrementally: only what was appended since the last look.
"""
import json
import os
import re
import time
from datetime import datetime
from pathlib import Path

RECENT = 600            # seconds a finished agent stays listed, and the longest an idle one may be silent
LONG = 7200             # an agent waiting for a tool or a permission, while its session is still busy
MAX_AGENTS = 8

# dollars per million tokens: input, output, cache read (cache writes are 1.25x / 2x the input price),
# and the multiplier of fast mode. The same list prices as the Launcher's ModelCatalog.
PRICES = {
    "claude-opus-5-6": (4, 20, 0.20, 2), "claude-opus-5-5": (4, 20, 0.20, 2), "claude-opus-5": (5, 25, 0.50, 2),
    "claude-opus-4-8": (5, 25, 0.50, 2), "claude-opus-4-7": (5, 25, 0.50, 1), "claude-opus-4-6": (5, 25, 0.50, 1),
    "claude-opus-4-5": (5, 25, 0.50, 1),
    "claude-sonnet-5-6": (2, 10, 0.10, 1), "claude-sonnet-5-5": (2, 10, 0.10, 1), "claude-sonnet-5": (2, 10, 0.20, 1),
    "claude-sonnet-4-6": (3, 15, 0.30, 1), "claude-sonnet-4-5": (3, 15, 0.30, 1),
    "claude-fable-5-2": (8, 40, 0.20, 2), "claude-fable-5-1": (10, 50, 0.25, 1), "claude-fable-5": (10, 50, 1.00, 1),
    "claude-mythos-5-2": (8, 40, 0.20, 2),
    "claude-haiku-5-5": (0.10, 0.50, 0.01, 1), "claude-haiku-4-5": (1, 5, 0.10, 1),
}
FAMILY_LATEST = {"opus": "claude-opus-5-6", "sonnet": "claude-sonnet-5-6", "fable": "claude-fable-5-2",
                 "haiku": "claude-haiku-5-5"}

TOOLS = {"Edit": "code", "Write": "code", "NotebookEdit": "code", "Bash": "run", "PowerShell": "run",
         "Read": "read", "Grep": "read", "Glob": "read", "WebSearch": "web", "WebFetch": "web",
         "Agent": "agents", "Task": "agents", "Workflow": "agents"}


def price_of(model):
    model = re.sub(r"\[.*\]$", "", model or "")
    model = re.sub(r"-\d{8}$", "", model)
    if model in PRICES:
        return PRICES[model]
    family = re.match(r"claude-([a-z]+)-", model)
    return PRICES.get(FAMILY_LATEST.get(family[1] if family else "", ""))   # None: unknown model


def usd(model, usage):
    """Equivalent cost of one reply, or None when the model has no known price."""
    price = price_of(model)
    if not price:
        return None
    rate_in, rate_out, rate_read, fast = price
    fresh, out = usage.get("input_tokens") or 0, usage.get("output_tokens") or 0
    read, created = usage.get("cache_read_input_tokens") or 0, usage.get("cache_creation_input_tokens") or 0
    detail = usage.get("cache_creation") or {}
    hour = detail.get("ephemeral_1h_input_tokens") or 0
    five = detail.get("ephemeral_5m_input_tokens")
    if five is None:
        five = created - hour
    if model.startswith("claude-haiku-5-5") and fresh + read + created > 100_000:
        rate_in, rate_out, rate_read = rate_in * 5, rate_out * 5, rate_read * 5   # long prompts cost 5x
    total = fresh * rate_in + out * rate_out + read * rate_read + five * rate_in * 1.25 + hour * rate_in * 2
    if usage.get("speed") == "fast":
        total *= fast
    return total / 1e6


def short_model(model):
    m = re.match(r"claude-([a-z]+)-(\d+)(?:-(\d{1,2})(?!\d))?", model or "")
    return f"{m[1].title()} {m[2]}" + (f".{m[3]}" if m[3] else "") if m else (model or "")[:14]


def seconds(stamp):
    return datetime.fromisoformat(stamp.replace("Z", "+00:00")).timestamp()


def target_of(block):
    data = block.get("input") or {}
    path = data.get("file_path") or data.get("notebook_path")
    if path:
        return os.path.basename(str(path))[:40]
    value = data.get("description") or data.get("pattern") or data.get("query") or data.get("url") or block.get("name")
    return str(value or "").replace("\n", " ")[:40]


class Reader:
    """One agent's transcript, read as it grows."""

    def __init__(self):
        self.offset = 0
        self.replies = {}     # message id -> (cost or None, new input tokens, output tokens)
        self.last = None      # latest timestamp in the file
        self.turn = None      # when the latest job arrived (the first prompt, or a message sent to it later)
        self.pending = {}     # tool_use id -> (act, target) of the tools still running

    def read(self, path):
        try:
            with path.open("rb") as f:
                f.seek(self.offset)
                chunk = f.read()
        except OSError:
            return
        end = chunk.rfind(b"\n") + 1
        self.offset += end
        for line in chunk[:end].splitlines():
            try:
                entry = json.loads(line)
                at = seconds(entry["timestamp"])
            except (ValueError, KeyError, TypeError, AttributeError):
                continue
            self.last = max(self.last or at, at)
            message = entry.get("message")
            if not isinstance(message, dict):
                continue
            content = message.get("content")
            blocks = [b for b in content if isinstance(b, dict)] if isinstance(content, list) else []
            if entry.get("type") == "assistant":
                usage, key = message.get("usage"), message.get("id") or entry.get("uuid")
                if isinstance(usage, dict) and message.get("model") != "<synthetic>":
                    out = usage.get("output_tokens") or 0
                    # the same reply comes once per block; older versions grew the output between copies
                    if key not in self.replies or out > self.replies[key][2]:
                        self.replies[key] = (usd(message.get("model"), usage),
                                             (usage.get("input_tokens") or 0) + (usage.get("cache_creation_input_tokens") or 0),
                                             out)
                for block in blocks:
                    if block.get("type") == "tool_use":
                        self.pending[block.get("id")] = (TOOLS.get(block.get("name"), "tool"), target_of(block))
            elif entry.get("type") == "user":
                results = [b for b in blocks if b.get("type") == "tool_result"]
                for block in results:
                    self.pending.pop(block.get("tool_use_id"), None)
                if not results:
                    self.turn = at

    def totals(self):
        """(tokens, equivalent cost or None when some reply has no known price)"""
        tokens = sum(r[1] + r[2] for r in self.replies.values())
        costs = [r[0] for r in self.replies.values()]
        return tokens, (None if any(c is None for c in costs) else sum(costs))


class Agents:
    def __init__(self, claude):
        self.projects = Path(claude) / "projects"
        self.where = {}       # session id -> its subagents folder
        self.readers = {}     # transcript path -> Reader
        self.meta = {}        # meta path -> (modified, data); an agent that is sent on again rewrites it
        self.totals = {"r": 0, "f": 0, "tk": 0, "usd": 0.0}   # of every agent found, before the list is cut

    def folder(self, session_id):
        path = self.where.get(session_id)
        if path and path.exists():
            return path
        for path in self.projects.glob(f"*/{session_id}/subagents"):
            self.where[session_id] = path
            return path
        return None

    def update(self, sessions, now=None):
        """sessions: [(id, project name, status)]. Returns the agents to show, running first."""
        now = now or time.time()
        found, seen = [], set()
        for session_id, project, status in sessions:
            folder = self.folder(session_id)
            if not folder:
                continue
            limit = LONG if status in ("busy", "waiting") else RECENT
            for transcript in folder.glob("agent-*.jsonl"):
                try:
                    age = now - transcript.stat().st_mtime
                    if age > limit:
                        continue
                    meta_path = transcript.with_suffix(".meta.json")
                    stamp = meta_path.stat().st_mtime_ns
                except OSError:
                    continue    # gone, or its meta file is written a moment after the transcript appears
                cached = self.meta.get(meta_path)
                if not cached or cached[0] != stamp:
                    try:
                        data = json.loads(meta_path.read_text(encoding="utf-8"))
                    except (OSError, ValueError):
                        continue
                    if not isinstance(data, dict):
                        continue
                    cached = self.meta[meta_path] = (stamp, data)
                meta = cached[1]
                reader = self.readers.setdefault(transcript, Reader())
                reader.read(transcript)
                if reader.last is None:
                    continue
                running = not meta.get("finished")
                if age > RECENT and not (running and reader.pending):
                    continue    # silent for long and not waiting on anything
                seen.add(transcript)
                seen.add(meta_path)
                tokens, cost = reader.totals()
                start = reader.turn or reader.last
                row = {"id": session_id[:8], "n": project[:24], "t": str(meta.get("agentType") or "agente")[:24],
                       "d": str(meta.get("description") or "").replace("\n", " ")[:60],
                       "m": short_model(meta.get("model")), "r": 1 if running else 0,
                       "secs": max(0, int((now if running else reader.last) - start)),
                       "tok": tokens, "usd": round(cost, 3) if cost is not None else -1}
                if running and reader.pending:
                    act, target = list(reader.pending.values())[-1]
                    row["a"], row["x"] = act, target[:30]
                elif running:
                    row["a"] = "think"
                found.append((0 if running else 1, start if running else -reader.last, row))
        found.sort(key=lambda item: item[:2])
        self.readers = {p: r for p, r in self.readers.items() if p in seen}
        self.meta = {p: m for p, m in self.meta.items() if p in seen}
        rows = [row for _, _, row in found]
        self.totals = {"r": sum(r["r"] for r in rows), "f": sum(1 - r["r"] for r in rows),
                       "tk": sum(r["tok"] for r in rows), "usd": round(sum(max(r["usd"], 0) for r in rows), 2)}
        return rows[:MAX_AGENTS]
