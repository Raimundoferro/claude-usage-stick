"""Feed the Chispa dashboard over USB with what Claude Code knows on this PC.

Reads (never writes) two things under ~/.claude:
  statusline-input.json  model, context and prompt cache of the last session drawn
  sessions/*.json        status of each open session (busy / waiting / idle)
The first one only exists if your status line script saves its stdin there.

    pip install pyserial
    python chispa.py            # find the board and keep feeding it
    python chispa.py --print    # show one message and exit
"""

import json
import os
import sys
import time
from pathlib import Path

CLAUDE = Path(os.environ.get("CLAUDE_CONFIG_DIR") or Path.home() / ".claude")
ESPRESSIF_VID = 0x303A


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


def snapshot(last):
    status = read_json(CLAUDE / "statusline-input.json") or last
    sessions = [s for s in map(read_json, (CLAUDE / "sessions").glob("*.json"))
                if s and s.get("pid") and alive(s["pid"])]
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


def open_board():
    import serial
    from serial.tools import list_ports
    for port in list_ports.comports():
        if port.vid == ESPRESSIF_VID:
            link = serial.Serial(baudrate=115200, timeout=1, write_timeout=2)
            link.port = port.device
            link.dtr = link.rts = False  # opening must not reset the board
            link.open()
            return link
    return None


def main():
    status = {}
    if "--print" in sys.argv:
        print(encode(snapshot(status)[0]).decode(), end="")
        return
    link = None
    while True:
        msg, status = snapshot(status)
        try:
            link = link or open_board()
            if link:
                link.write(encode(msg))
                link.reset_input_buffer()
        except OSError:  # unplugged, or the port is taken (flashing)
            if link:
                link.close()
            link = None
        time.sleep(1)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
