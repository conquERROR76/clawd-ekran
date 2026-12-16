"""Antigravity lifecycle hook & installer for ClawdPad.

Reads Antigravity camelCase hook JSON from stdin and writes a tiny state JSON
file per conversation into C:\\isler\\clawd\\durum (if it exists) or
%LOCALAPPDATA%\\ClawdPad\\durum\\agy_<conversationId>.json.

Always prints "{}" to stdout and exits 0 so it never blocks Antigravity.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import sys
import time
from typing import Any

LONG_TURN_SEC = 120.0

EDIT_TOOLS = ("edit_file", "write_file", "multi_replace_file_content", "replace_file_content")
READ_TOOLS = ("read_file", "find_by_name", "grep_search", "list_dir", "view_file", "view_file_outline")
SEARCH_TOOLS = ("search_web", "read_url_content", "search_marketplace")
PLAN_TOOLS = ("update_steps", "exit_plan_mode", "enter_plan_mode", "update_focus")
AGENT_TOOLS = ("invoke_subagent", "run_workflow", "send_message", "manage_subagents", "swarm")
VIDEO_CMDS = ("ffmpeg", "ffprobe", "remotion", "hyperframes", "filmcraft")
INSTALL_CMDS = ("pip install", "pip3 install", "npm install", "npm i ", "pnpm ", "winget ", "git clone", "pio ")


def resolve_durum_dirs() -> list[Path]:
    dirs: list[Path] = []
    primary = Path(r"C:\isler\clawd\durum")
    if primary.exists() or primary.parent.exists():
        dirs.append(primary)
    local_app = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
    fallback = Path(local_app) / "ClawdPad" / "durum"
    if fallback not in dirs:
        dirs.append(fallback)
    return dirs


def target_durum_dir() -> Path:
    primary = Path(r"C:\isler\clawd\durum")
    if primary.is_dir():
        return primary
    local_app = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
    return Path(local_app) / "ClawdPad" / "durum"


def map_tool_category(tool_name: str, args: dict[str, Any] | None) -> str:
    n = (tool_name or "").lower().strip()
    if n in EDIT_TOOLS:
        return "kod"
    if n in READ_TOOLS:
        return "okuma"
    if n in SEARCH_TOOLS:
        return "arama"
    if n == "ask_question":
        return "onay"
    if n in PLAN_TOOLS:
        return "plan"
    if n in AGENT_TOOLS:
        return "ajan"
    if n == "run_command":
        cmd = str((args or {}).get("CommandLine") or "").lower().replace("\\", "/")
        if "telegram_bildirim/gonder.py" in cmd:
            return "telegram"
        if any(k in cmd for k in VIDEO_CMDS):
            return "video"
        if any(k in cmd for k in INSTALL_CMDS):
            return "kurulum"
        return "calisma"
    if "image" in n:
        return "gorsel"
    return "calisma"


def _first_words(text: str, limit: int = 40) -> str:
    words = str(text or "").replace("\n", " ").split()
    return " ".join(words[:5])[:limit]


def process_hook_payload(data: dict[str, Any], dry_run: bool = False) -> dict[str, Any] | None:
    t0 = time.time()
    conv_id = str(data.get("conversationId") or "").strip()
    if not conv_id or any(c in conv_id for c in "/\\:."):
        return None

    ev = str(data.get("hookEventName") or "").strip()
    durum_dir = target_durum_dir()
    path = durum_dir / f"agy_{conv_id}.json"

    old: dict[str, Any] = {}
    if path.exists():
        try:
            old = json.loads(path.read_text(encoding="utf-8"))
        except Exception:
            old = {}

    if float(old.get("zaman", 0)) > t0:
        return None

    cat: str | None = None
    tool = ""
    tool_call = data.get("toolCall") if isinstance(data.get("toolCall"), dict) else {}

    if ev == "SessionStart":
        cat = "bosta"
    elif ev == "PreInvocation":
        cat = "dusun"
    elif ev == "PreToolUse":
        tool = str(tool_call.get("name") or "")
        args = tool_call.get("args") if isinstance(tool_call.get("args"), dict) else {}
        cat = map_tool_category(tool, args)
    elif ev == "PostToolUse":
        tool = str(tool_call.get("name") or "")
        if data.get("error"):
            cat = "hata"
        else:
            args = tool_call.get("args") if isinstance(tool_call.get("args"), dict) else {}
            cat = map_tool_category(tool, args)
            if cat == "onay":
                cat = "calisma"
    elif ev == "Stop":
        long_turn = (t0 - float(old.get("tur_baslangic", t0))) >= LONG_TURN_SEC
        cat = "kutlama" if long_turn and old.get("kategori") not in ("hata", "onay") else "bosta"
    else:
        return None

    ws_paths = data.get("workspacePaths")
    cwd = str(data.get("cwd") or "")
    if not cwd and isinstance(ws_paths, list) and ws_paths:
        cwd = str(ws_paths[0] or "")
    if not cwd:
        cwd = str(old.get("cwd") or "")

    label = str(old.get("etiket") or "")
    last_inp = str(data.get("lastUserInput") or "")
    if last_inp and (not label or ev == "PreInvocation"):
        new_lbl = _first_words(last_inp)
        if new_lbl:
            label = new_lbl

    inv_num = data.get("invocationNum")
    tur_start = t0 if (ev == "PreInvocation" and (inv_num == 0 or inv_num is None)) else float(old.get("tur_baslangic", t0))

    state = {
        "app": "antigravity",
        "model": str(data.get("modelName") or old.get("model") or "")[:32],
        "kategori": cat,
        "olay": ev,
        "arac": tool[:60],
        "zaman": t0,
        "baslangic": float(old.get("baslangic", t0)),
        "cwd": cwd,
        "etiket": label,
        "transcript": str(data.get("transcriptPath") or old.get("transcript") or ""),
        "tur_baslangic": tur_start,
    }

    if not dry_run:
        durum_dir.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(".json.tmp")
        tmp.write_text(json.dumps(state, ensure_ascii=False), encoding="utf-8")
        os.replace(tmp, path)
    return state


def install_agy_hooks(hooks_path: Path | None = None) -> Path:
    """Safely add or update 'clawdpad-tracker' in ~/.gemini/config/hooks.json."""
    target = hooks_path or (Path.home() / ".gemini" / "config" / "hooks.json")
    target.parent.mkdir(parents=True, exist_ok=True)

    existing: dict[str, Any] = {}
    if target.exists():
        try:
            loaded = json.loads(target.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                existing = loaded
        except Exception:
            existing = {}

    py_exe = sys.executable
    hook_script = str(Path(__file__).resolve())
    cmd = f'"{py_exe}" "{hook_script}"'

    existing["clawdpad-tracker"] = {
        "SessionStart": [
            {"type": "command", "command": cmd, "timeout": 5},
        ],
        "PreInvocation": [
            {"type": "command", "command": cmd, "timeout": 5},
        ],
        "PreToolUse": [
            {
                "matcher": "*",
                "hooks": [{"type": "command", "command": cmd, "timeout": 5}],
            }
        ],
        "PostToolUse": [
            {
                "matcher": "*",
                "hooks": [{"type": "command", "command": cmd, "timeout": 5}],
            }
        ],
        "Stop": [
            {"type": "command", "command": cmd, "timeout": 5},
        ],
    }

    tmp = target.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(existing, ensure_ascii=False, indent=2), encoding="utf-8")
    os.replace(tmp, target)
    return target


def main() -> int:
    ap = argparse.ArgumentParser(description="ClawdPad Antigravity Hook")
    ap.add_argument("--install", action="store_true", help="Install clawdpad-tracker into ~/.gemini/config/hooks.json")
    ap.add_argument("--dry-run", action="store_true", help="Parse stdin and print state without writing files")
    args = ap.parse_args()

    if args.install:
        out_path = install_agy_hooks()
        print(f"Antigravity hooks installed -> {out_path}")
        return 0

    dry = args.dry_run or (os.environ.get("CLAWD_HOOK_TEST") == "1")
    try:
        raw = sys.stdin.buffer.read().decode("utf-8", errors="replace") if sys.stdin else ""
        if raw.strip():
            data = json.loads(raw)
            if isinstance(data, dict):
                res = process_hook_payload(data, dry_run=dry)
                if args.dry_run:
                    sys.stdout.write(json.dumps(res or {}, ensure_ascii=False) + "\n")
                    return 0
    except Exception:
        pass
    sys.stdout.write("{}\n")
    sys.stdout.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
