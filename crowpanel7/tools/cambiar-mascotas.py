#!/usr/bin/env python3
"""Change which mascots are loaded on the 7" screen (it holds two at a time).

    python tools/cambiar-mascotas.py gato robot
    python tools/cambiar-mascotas.py chamy astronauta

It packs the chosen mascots (tools/mkanim.py), pauses the PC program that talks to
the screen, writes them to the screen's flash over USB (about 2 minutes) and
starts the program again. Nothing needs to be recompiled. Needs pyserial and
esptool (pip install pyserial esptool pillow).

Mascots in anim/: chamy, astronauta, gato, robot.
"""
import os
import subprocess
import sys
import time
from pathlib import Path

import serial.tools.list_ports

HERE = Path(__file__).resolve().parent
OFFSET = "0x310000"   # start of the "anim" partition, see partitions.csv
VID_PID = (0x1A86, 0x7522)   # the screen's CH340K USB chip


def find_port():
    for p in serial.tools.list_ports.comports():
        if (p.vid, p.pid) == VID_PID:
            return p.device
    sys.exit("No encuentro la pantalla: ¿está conectada por USB? (usa --port COMx para indicarla)")


def companion_processes():
    """ids of the running companion/chispa.py (Windows)."""
    if os.name != "nt":
        return []
    script = ("Get-CimInstance Win32_Process | Where-Object { $_.CommandLine -match 'chispa\\.py' -and "
              "$_.Name -match 'python' } | ForEach-Object { $_.ProcessId }")
    out = subprocess.run(["powershell", "-NoProfile", "-Command", script], capture_output=True, text=True).stdout
    return [int(x) for x in out.split()]


def main():
    args = sys.argv[1:]
    port = None
    if "--port" in args:
        i = args.index("--port")
        port = args[i + 1]
        del args[i:i + 2]
    names = args or ["gato", "robot"]

    subprocess.run([sys.executable, str(HERE / "mkanim.py"), *names], check=True)
    port = port or find_port()

    running = companion_processes()
    for pid in running:
        subprocess.run(["powershell", "-NoProfile", "-Command", f"Stop-Process -Id {pid} -Force"])
    if running:
        time.sleep(1)
    try:
        subprocess.run([sys.executable, "-m", "esptool", "--port", port, "--baud", "230400",
                        "write_flash", OFFSET, str(HERE.parent / "anim" / "mascotas.bin")], check=True)
    finally:
        link = Path(os.environ.get("APPDATA", "")) / "Microsoft/Windows/Start Menu/Programs/Startup/Chispa pantalla.lnk"
        if running and link.exists():
            os.startfile(link)   # the same shortcut that starts it with Windows
            print("Programa del PC en marcha otra vez.")
    print("Listo: toca el texto bajo la mascota para cambiar entre las dos cargadas.")


if __name__ == "__main__":
    main()
