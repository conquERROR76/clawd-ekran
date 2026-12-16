"""Portable GUI-less launcher for ClawdPad_Studio.exe.

Starts the USB auto-bridge + ClawdPad Studio web server (http://127.0.0.1:8765)
and System Tray icon without popping up a terminal window or using .bat/.vbs.
Pass `--background` (used by Windows Startup) to skip opening the browser tab.
"""
from __future__ import annotations

import os
from pathlib import Path
import sys
import urllib.request
import webbrowser

_HERE = Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else Path(__file__).resolve().parent
if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(_HERE))

from kopru import main as kopru_main
from studio_app import STUDIO_HOST, STUDIO_PORT


def _studio_already_running() -> bool:
    try:
        with urllib.request.urlopen(f"http://{STUDIO_HOST}:{STUDIO_PORT}/api/state", timeout=0.8) as r:
            return r.status == 200
    except Exception:
        return False


def main() -> int:
    bg_mode = "--background" in sys.argv[1:]
    if _studio_already_running():
        if not bg_mode:
            webbrowser.open(f"http://{STUDIO_HOST}:{STUDIO_PORT}")
        return 0

    log_dir = _HERE / "logs"
    log_dir.mkdir(exist_ok=True)
    log_file = open(log_dir / "clawdpad_studio.log", "a", encoding="utf-8", buffering=1)
    if sys.stdout is None:
        sys.stdout = log_file
    if sys.stderr is None:
        sys.stderr = log_file

    # Keep user config & caches alongside the portable EXE folder
    os.chdir(str(_HERE))
    argv = [sys.argv[0], "--auto"]
    if not bg_mode:
        argv.append("--open-studio")
    sys.argv = argv
    return kopru_main()


if __name__ == "__main__":
    raise SystemExit(main())
