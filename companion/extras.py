"""Extra facts for the 7" screen: git, task list, last request, today and streak.

Everything is read locally from ~/.claude, git and (if present) Claude Launcher.
"""

import json
import os
import subprocess
import time
from datetime import date, datetime, timedelta
from pathlib import Path

NO_WINDOW = 0x08000000 if os.name == "nt" else 0  # pythonw must not flash a console


def local_date(stamp):
    return datetime.fromisoformat(stamp.replace("Z", "+00:00")).astimezone().date()


# ── git ──
_git = {}


def git(cwd):
    """(branch, files with uncommitted changes), refreshed every 20 s."""
    when, value = _git.get(cwd, (0, ("", 0)))
    if time.time() - when < 20:
        return value
    value = ("", 0)
    try:
        out = subprocess.run(["git", "--no-optional-locks", "-C", cwd, "status", "--porcelain", "--branch"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace",
                             timeout=3, creationflags=NO_WINDOW)
        if out.returncode == 0:
            lines = out.stdout.splitlines()
            branch = lines[0][3:].split("...")[0] if lines else ""
            value = (branch.replace("No commits yet on ", ""), len(lines) - 1)
    except (OSError, subprocess.SubprocessError):
        pass
    _git[cwd] = (time.time(), value)
    return value


# ── the request being worked on ──
def last_request(entries):
    """(text, timestamp) of the newest thing the person typed, or None."""
    for entry in entries:
        if entry["type"] != "user" or entry.get("isMeta") or entry.get("isCompactSummary"):
            continue
        content = (entry.get("message") or {}).get("content")
        if isinstance(content, list):
            if any(b.get("type") == "tool_result" for b in content):
                continue
            content = " ".join(b.get("text", "") for b in content if b.get("type") == "text")
        text = " ".join(str(content or "").split())
        if text and not text.startswith(("<", "[Request interrupted", "Caveat:")):
            return text[:120], entry["at"]
    return None


# ── task list ──
_tasks = {}  # transcript path -> [offset, {id: [subject, status]}]


def tasks(claude, session_id):
    """(done, total, current task) from TodoWrite or TaskCreate/TaskUpdate."""
    for path in (claude / "projects").glob(f"*/{session_id}.jsonl"):
        state = _tasks.setdefault(str(path), [0, {}])
        try:
            with path.open("rb") as f:
                f.seek(state[0])
                chunk = f.read()
        except OSError:
            break
        end = chunk.rfind(b"\n") + 1
        state[0] += end
        for line in chunk[:end].splitlines():
            if b'"TodoWrite"' not in line and b'"TaskCreate"' not in line and b'"TaskUpdate"' not in line:
                continue
            try:
                entry = json.loads(line)
                blocks = entry["message"]["content"]
                if entry.get("isSidechain"):
                    continue
            except (ValueError, KeyError, TypeError):
                continue
            for block in blocks if isinstance(blocks, list) else []:
                if block.get("type") != "tool_use":
                    continue
                data, name, items = block.get("input") or {}, block.get("name"), state[1]
                if name == "TodoWrite":
                    items.clear()
                    for number, todo in enumerate(data.get("todos") or [], 1):
                        items[str(number)] = [todo.get("content", ""), todo.get("status")]
                elif name == "TaskCreate":
                    items[str(len(items) + 1)] = [data.get("subject", ""), "pending"]
                elif name == "TaskUpdate" and str(data.get("taskId")) in items:
                    task = items[str(data["taskId"])]
                    task[0] = data.get("subject") or task[0]
                    task[1] = data.get("status") or task[1]
        live = [t for t in state[1].values() if t[1] != "deleted"]
        done = sum(t[1] == "completed" for t in live)
        if live and done < len(live):
            current = next((t for t in live if t[1] == "in_progress"),
                           next(t for t in live if t[1] != "completed"))
            return done, len(live), current[0][:60]
        break
    return None


# ── today and streak ──
class Today:
    """Responses, output tokens and projects of the day, reading only what is new."""

    def __init__(self, claude):
        self.claude = claude
        self.day = None
        self.past_days = self.launcher_days()

    def launcher_days(self):
        """Days with activity according to Claude Launcher's cache."""
        base = os.environ.get("APPDATA")
        days = set()
        if base:
            try:
                raw = (Path(base) / "ClaudeLauncher" / "transcripts-cache.json").read_text(encoding="utf-8-sig")
                for file in json.loads(raw)["Files"]:
                    days.update(local_date(u["Utc"]) for u in (file.get("Usage") or {}).values())
            except (OSError, ValueError, KeyError, TypeError, AttributeError):
                pass
        return days

    def streak(self):
        """Consecutive days with activity, ending today (or yesterday)."""
        days = self.past_days | ({self.day} if self.replies else set())
        current = self.day if self.day in days else self.day - timedelta(days=1)
        count = 0
        while current in days:
            count, current = count + 1, current - timedelta(days=1)
        return count

    def update(self):
        today = date.today()
        if today != self.day:
            if self.day and self.replies:
                self.past_days.add(self.day)
            self.day, self.offsets, self.replies, self.projects = today, {}, {}, set()
        midnight = datetime.combine(today, datetime.min.time()).timestamp()
        for path in (self.claude / "projects").glob("**/*.jsonl"):
            try:
                size = path.stat().st_size
                if path.stat().st_mtime < midnight or size == self.offsets.get(path, 0):
                    continue
                with path.open("rb") as f:
                    f.seek(self.offsets.get(path, 0))
                    chunk = f.read()
            except OSError:
                continue
            end = chunk.rfind(b"\n") + 1
            self.offsets[path] = self.offsets.get(path, 0) + end
            for line in chunk[:end].splitlines():
                if b'"usage"' not in line:
                    continue
                try:
                    entry = json.loads(line)
                    message = entry["message"]
                    output = message["usage"].get("output_tokens", 0)
                    if local_date(entry["timestamp"]) != today or message.get("model") == "<synthetic>":
                        continue
                    # one reply spans several lines, one per block: keep the largest figure
                    key = message.get("id") or entry.get("uuid")
                    self.replies[key] = max(output, self.replies.get(key, 0))
                    self.projects.add(str(entry.get("cwd", "")).lower())
                except (ValueError, KeyError, TypeError, AttributeError):
                    continue
        return {"tr": len(self.replies), "tk": sum(self.replies.values()), "tp": len(self.projects),
                "streak": self.streak()}
