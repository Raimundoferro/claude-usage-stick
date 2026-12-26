"""Feed the Chispa dashboards over USB with what Claude Code knows on this PC.

Reads (never writes) two things under ~/.claude:
  statusline-input.json  model, context and prompt cache of the last session drawn
  sessions/*.json        status of each open session (busy / waiting / idle)
The first one only exists if your status line script saves its stdin there.

    pip install pyserial
    python chispa.py            # find the boards and keep feeding them
    python chispa.py --print    # show one message per kind of board and exit

Two boards are fed: the T-Display S3, and the CrowPanel Advance 7" (which has no
WiFi of its own here, so it also gets the limits, the session list and a week of
history, kept in ~/.claude/chispa-history.json).
"""

import json
import os
import re
import sys
import time
from datetime import datetime
from pathlib import Path

import agents
import extras

CLAUDE = Path(os.environ.get("CLAUDE_CONFIG_DIR") or Path.home() / ".claude")
ESPRESSIF_VID = 0x303A                  # T-Display S3 (native USB)
CROWPANEL_USB = (0x1A86, 0x7522)        # CrowPanel Advance 7" (CH340K)
HISTORY = CLAUDE / "chispa-history.json"
SLOT, SLOTS = 7200, 84                  # one sample every 2 h, one week


def alive(pid):
    if os.name != "nt":
        try:
            os.kill(pid, 0)
            return True
        except PermissionError:
            return True
        except OSError:
            return False
    import ctypes
    k = ctypes.windll.kernel32
    handle = k.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return False
    code = ctypes.c_ulong()
    k.GetExitCodeProcess(handle, ctypes.byref(code))
    k.CloseHandle(handle)
    return code.value == 259  # STILL_ACTIVE


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None  # missing, or caught halfway through a write


def open_sessions():
    return [s for s in map(read_json, (CLAUDE / "sessions").glob("*.json"))
            if s and s.get("pid") and alive(s["pid"])]


def snapshot(last):
    status = read_json(CLAUDE / "statusline-input.json") or last
    sessions = open_sessions()
    states = [s.get("status") for s in sessions]
    msg = {"open": len(sessions), "busy": states.count("busy"), "waiting": states.count("waiting")}

    msg["model"] = (status.get("model") or {}).get("display_name", "")[:23]
    workspace = status.get("workspace") or {}
    folder = workspace.get("project_dir") or status.get("cwd") or ""
    msg["project"] = os.path.basename(folder.rstrip("\\/"))[:30]
    used = (status.get("context_window") or {}).get("used_percentage")
    if used is not None:
        msg["ctx"] = round(used)

    cache = status.get("prompt_cache") or {}
    if cache.get("caching_observed"):
        left = (cache.get("expires_at") or 0) - time.time()
        msg["cache_left"] = max(0, int(left)) if cache.get("warm") is not False else 0
        msg["cache_ttl"] = 300 if cache.get("ttl") == "5m" else 3600
    return msg, status


def encode(msg):
    return (json.dumps(msg, ensure_ascii=False, separators=(",", ":")) + "\n").encode()


def cache_left(status):
    cache = status.get("prompt_cache") or {}
    if not cache.get("caching_observed"):
        return None
    left = (cache.get("expires_at") or 0) - time.time()
    left = max(0, int(left)) if cache.get("warm") is not False else 0
    return left, 300 if cache.get("ttl") == "5m" else 3600


def model_name(model_id):
    m = re.match(r"claude-([a-z]+)-(\d+)(?:-(\d{1,2})(?!\d))?", model_id or "")
    return f"{m[1].title()} {m[2]}" + (f".{m[3]}" if m[3] else "") if m else (model_id or "")


_tails = {}


def transcript_tail(session_id):
    """Last entries of a session's transcript, newest first, sidechains left out."""
    for path in (CLAUDE / "projects").glob(f"*/{session_id}.jsonl"):
        try:
            stat = path.stat()
            key = (stat.st_mtime_ns, stat.st_size)
            cached = _tails.get(session_id)
            if cached and cached[0] == key:
                return cached[1]
            with path.open("rb") as f:
                f.seek(max(0, stat.st_size - 300_000))
                lines = f.read().splitlines()
        except OSError:
            break
        entries = []
        for line in reversed(lines):
            try:
                entry = json.loads(line)
                if entry.get("type") not in ("user", "assistant") or entry.get("isSidechain"):
                    continue
                entry["at"] = datetime.fromisoformat(entry["timestamp"].replace("Z", "+00:00")).timestamp()
            except (ValueError, KeyError, TypeError, AttributeError):
                continue
            entries.append(entry)
            if len(entries) >= 300:
                break
        _tails[session_id] = (key, entries)
        return entries
    return []


def from_transcript(entries):
    """Model and cache expiry, for sessions whose status line we have not seen."""
    for entry in entries:
        message = entry.get("message") or {}
        usage = message.get("usage")
        if entry["type"] != "assistant" or not usage or message.get("model") == "<synthetic>":
            continue
        ttl = 3600 if (usage.get("cache_creation") or {}).get("ephemeral_1h_input_tokens") else 300
        return model_name(message.get("model")), entry["at"] + ttl, ttl
    return None


TOOLS = {"Edit": "code", "Write": "code", "NotebookEdit": "code", "Bash": "run", "PowerShell": "run",
         "Read": "read", "Grep": "read", "Glob": "read", "WebSearch": "web", "WebFetch": "web",
         "Agent": "agents", "Task": "agents", "Workflow": "agents", "AskUserQuestion": "wait"}


def target_of(block):
    data = block.get("input") or {}
    path = data.get("file_path") or data.get("notebook_path")
    if path:
        return os.path.basename(str(path))[:40]
    value = data.get("description") or data.get("pattern") or data.get("query") or data.get("url") or block.get("name")
    return str(value or "").replace("\n", " ")[:40]


def activity(entries, now):
    """What a busy session is doing, judged from the end of its transcript.

    The transcript only gets a block once it is complete, so while Claude is
    generating there is nothing newer than the previous result: "think"."""
    if not entries:
        return "tool", ""
    answered = set()
    for index, entry in enumerate(entries):
        content = (entry.get("message") or {}).get("content")
        blocks = content if isinstance(content, list) else []
        if entry["type"] == "user":
            results = [b for b in blocks if b.get("type") == "tool_result"]
            if not results:
                break  # the prompt that started this turn
            answered.update(b.get("tool_use_id") for b in results)
            if index == 0 and now - entry["at"] < 6 and any(b.get("is_error") for b in results):
                return "oops", ""
            continue
        for block in reversed(blocks):
            if block.get("type") != "tool_use":
                continue
            # still running, or so recent that it is worth showing a moment longer
            if block.get("id") not in answered or now - entry["at"] < 20:
                return TOOLS.get(block.get("name"), "tool"), target_of(block)
            return "think", ""
        if index == 0 and now - entry["at"] < 8 and any(b.get("type") == "text" for b in blocks):
            return "talk", ""
    return "think", ""


ACHIEVEMENTS = {
    "first": "Hola, Claude", "sessions-50": "Conversador", "sessions-250": "Sin parar de hablar",
    "prompts-1000": "Teclas gastadas", "streak-7": "Semana en llamas", "streak-30": "Imparable",
    "days-100": "Veterano", "night": "Ave nocturna", "early": "Madrugador", "weekend": "Sin descanso",
    "lines-10k": "Constructor", "lines-100k": "Arquitecto", "clean": "Limpieza a fondo", "tools-5k": "Manitas",
    "tokens-100m": "En órbita", "tokens-1b": "Intergaláctico", "cache-90": "Reciclador",
    "saved-100": "Hucha llena", "families": "Paleta completa", "projects": "Multitarea", "marathon": "Maratón",
    "big-day": "Día épico", "team": "Jefe de equipo", "compact": "Memoria llena",
}


def unlocked_achievements():
    """Ids saved by Claude Launcher, or None if it is not installed."""
    base = os.environ.get("APPDATA")
    if not base:
        return None
    try:
        saved = json.loads((Path(base) / "ClaudeLauncher" / "settings.json").read_text(encoding="utf-8-sig"))
        return set(saved.get("seenAchievements") or [])
    except (OSError, ValueError, AttributeError):
        return None


class Feed:
    """What the CrowPanel needs, remembered between polls."""

    def __init__(self):
        self.status = {}      # last status line seen
        self.by_session = {}  # session id -> its last status line
        self.limits = {}      # "five_hour" / "seven_day" -> last value seen
        self.was_busy = {}    # session id -> when it was last seen working
        self.requests = {}    # session id -> (last thing typed, when)
        self.busy_since = {}  # session id -> fallback for the start of the turn
        self.today = extras.Today(CLAUDE)
        self.agents = agents.Agents(CLAUDE)
        self.achievements = unlocked_achievements()
        self.achievement = ("", 0)  # title and until when to celebrate it
        saved = read_json(HISTORY) or {}
        self.history = {int(k): v for k, v in saved.items()}

    def limit(self, name):
        value = self.limits.get(name)
        if not value:
            return -1, -1
        left = int((value.get("resets_at") or 0) - time.time())
        used = value.get("used_percentage", -1) if left > 0 else 0  # already reset
        return round(used), max(0, left)

    def message(self):
        self.status = read_json(CLAUDE / "statusline-input.json") or self.status
        status = self.status
        if status.get("session_id"):
            self.by_session[status["session_id"]] = status
        self.limits.update(status.get("rate_limits") or {})

        sessions = open_sessions()
        rank = {"waiting": 0, "busy": 1}
        sessions.sort(key=lambda x: (rank.get(x.get("status"), 2), -x.get("updatedAt", 0)))
        states = [x.get("status") for x in sessions]
        now = time.time()
        msg = {"t": int(now + datetime.now().astimezone().utcoffset().total_seconds()),
               "model": (status.get("model") or {}).get("display_name", "")[:23],
               "open": len(sessions), "busy": states.count("busy"), "waiting": states.count("waiting"), "s": []}
        msg["h5"], msg["h5_left"] = self.limit("five_hour")
        msg["d7"], msg["d7_left"] = self.limit("seven_day")
        names = [(x.get("sessionId", ""), os.path.basename((x.get("cwd") or "").rstrip("\\/")), x.get("status"))
                 for x in sessions]
        try:
            team = self.agents.update(names, now)
        except Exception:   # a odd file must not stop the rest of the screen
            team = []
            self.agents.totals = {"r": 0, "f": 0, "tk": 0, "usd": 0.0}
        running = {}
        for agent in team:
            if agent["r"]:
                running[agent["id"]] = running.get(agent["id"], 0) + 1
        rows = []
        for session in sessions:
            sid = session.get("sessionId", "")
            state = session.get("status")
            seen = self.by_session.get(sid)
            entries = transcript_tail(sid)
            row = {"id": sid[:8], "n": os.path.basename((session.get("cwd") or "").rstrip("\\/"))[:40],
                   "st": {"waiting": "w", "busy": "b"}.get(state, "i"), "a": "idle"}
            target = ""
            if state == "busy":
                self.was_busy[sid] = now
                row["a"], target = activity(entries, now)
            elif state == "waiting":
                row["a"] = "wait"
            elif now - self.was_busy.get(sid, 0) < 8:
                row["a"] = "done"
            if running.get(sid[:8]):
                row["na"] = running[sid[:8]]
            if session.get("waitingFor"):
                row["why"] = str(session["waitingFor"])[:60]
            recent = from_transcript(entries)
            if seen:
                row["m"] = (seen.get("model") or {}).get("display_name", "")[:23]
                used = (seen.get("context_window") or {}).get("used_percentage")
                if used is not None:
                    row["ctx"] = round(used)
            elif recent:
                row["m"] = recent[0]
            # the transcript is fresher than a status line drawn a while ago
            if recent:
                row["cl"], row["ttl"] = max(0, int(recent[1] - now)), recent[2]
            elif seen and cache_left(seen):
                row["cl"], row["ttl"] = cache_left(seen)
            self.details(row, session, seen, entries, now)
            rows.append((row, target, session.get("updatedAt", 0)))

        # Chamy follows one session: one that waits, else the latest one working, else the latest one
        if rows:
            order = {"w": 2, "b": 1}
            row, target, _ = max(rows, key=lambda r: (order.get(r[0]["st"], 0), r[0]["a"] == "done", r[2]))
            msg.update(act=row["a"], actx=target, pn=row["n"], model=row.get("m") or msg["model"], focus=row["id"])
            for key, name in (("ctx", "ctx"), ("cl", "cache_left"), ("ttl", "cache_ttl")):
                if key in row:
                    msg[name] = row[key]

        # the followed session always travels, whatever its place in the list
        ordered = [r[0] for r in rows]
        if rows:
            ordered.sort(key=lambda r: r["id"] != msg["focus"])
        msg["s"] = ordered[:4]
        msg["ag"], msg["agt"] = team, self.agents.totals
        msg["today"] = self.today.update()
        msg["eta5"] = self.runs_out(msg["h5"], msg["h5_left"])

        unlocked = unlocked_achievements()
        if unlocked is not None:
            if self.achievements is not None:
                for new in unlocked - self.achievements:
                    self.achievement = (ACHIEVEMENTS.get(new, new), now + 20)
            self.achievements = unlocked
        if now < self.achievement[1]:
            msg["ach"] = self.achievement[0]
        while msg["ag"] and len(encode(msg)) > 7000:   # the screen drops lines longer than that
            msg["ag"].pop()
        self.record(msg)
        return msg

    def details(self, row, session, seen, entries, now):
        sid, cwd = session.get("sessionId", ""), session.get("cwd") or ""
        row["br"], row["dirty"] = extras.git(cwd) if cwd else ("", 0)
        request = extras.last_request(entries)
        if request:
            self.requests[sid] = request
        if sid in self.requests:
            row["ask"] = self.requests[sid][0]
        if session.get("status") == "busy":
            start = self.busy_since.setdefault(sid, now)
            if sid in self.requests:
                start = min(start, self.requests[sid][1])
            row["secs"] = int(now - start)
        else:
            self.busy_since.pop(sid, None)
        todo = extras.tasks(CLAUDE, sid)
        if todo:
            row["done"], row["total"], row["task"] = todo
        cost = (seen or {}).get("cost") or {}
        if cost:
            row["add"], row["del"] = cost.get("total_lines_added", 0), cost.get("total_lines_removed", 0)
            row["usd"] = round(cost.get("total_cost_usd", 0), 2)

    @staticmethod
    def runs_out(used, left):
        """Seconds until the 5-hour limit is spent at this rate, or -1 if it lasts."""
        elapsed = 5 * 3600 - left
        if left <= 0 or used < 5 or elapsed < 900:
            return -1
        eta = int(elapsed * (100 - used) / used)
        return eta if eta < left else -1

    def record(self, msg):
        if msg["d7"] < 0:
            return
        slot = int(time.time() // SLOT)
        sample = [msg["h5"], msg["d7"]]
        if self.history.get(slot) == sample:
            return
        self.history[slot] = sample
        self.history = {k: v for k, v in self.history.items() if k > slot - SLOTS}
        try:
            HISTORY.write_text(json.dumps(self.history), encoding="utf-8")
        except OSError:
            pass  # the chart just starts over next time

    def history_message(self):
        slot = int(time.time() // SLOT)
        week = [self.history.get(k, [-1, -1]) for k in range(slot - SLOTS + 1, slot + 1)]
        return {"hh": [v[0] for v in week], "hw": [v[1] for v in week]}


def boards():
    from serial.tools import list_ports
    found = {}
    for port in list_ports.comports():
        if port.vid == ESPRESSIF_VID:
            found[port.device] = False
        elif (port.vid, port.pid) == CROWPANEL_USB:
            found[port.device] = True
    return found  # port -> is it the CrowPanel


def open_port(device):
    import serial
    link = serial.Serial(baudrate=115200, timeout=1, write_timeout=2)
    link.port = device
    link.dtr = link.rts = False  # opening must not reset the board
    link.open()
    return link


def main():
    status, feed = {}, Feed()
    if "--print" in sys.argv:
        print(encode(snapshot(status)[0]).decode(), end="")
        print(encode(feed.message()).decode(), end="")
        return
    links, tick = {}, 0
    while True:
        small, status = snapshot(status)
        big = feed.message()
        for device, is_panel in boards().items():
            try:
                if device not in links:
                    links[device] = open_port(device)
                    fresh = True
                else:
                    fresh = False
                link = links[device]
                link.write(encode(big if is_panel else small))
                if is_panel and (fresh or tick % 30 == 0):
                    link.write(encode(feed.history_message()))
                link.reset_input_buffer()
            except OSError:  # unplugged, or the port is taken (flashing)
                if device in links:
                    links.pop(device).close()
        tick += 1
        time.sleep(1)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
