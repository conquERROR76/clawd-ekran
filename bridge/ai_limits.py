"""Multi-AI quota reader for Clawd Ekran (Claude Code, Antigravity, ChatGPT/Codex).

- Claude Code: read-only OAuth usage query using ~/.claude/.credentials.json (never modifies creds).
- ChatGPT / Codex: reads latest rate_limits event from ~/.codex/sessions/**/*.jsonl.
- Antigravity (and manual overrides): reads bridge/limits_manual.json when present; otherwise returns -1 ('--').
"""
from __future__ import annotations

from datetime import datetime
import glob
import json
import os
from pathlib import Path
import time
from typing import Any
import urllib.request

CLAUDE_USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
TR_DAYS = ["Pzt", "Sal", "Car", "Per", "Cum", "Cmt", "Paz"]


def _fmt_countdown(reset_ts: float) -> str:
    if not reset_ts:
        return "-"
    rem = int(reset_ts - time.time())
    if rem <= 0:
        return "0d"
    hrs = rem // 3600
    mins = (rem % 3600) // 60
    if hrs >= 24:
        days = hrs // 24
        return f"{days}g {hrs % 24}s"
    if hrs > 0:
        return f"{hrs}s {mins}d"
    return f"{mins}d"


def _fmt_week_reset(reset_ts: float) -> str:
    if not reset_ts:
        return "-"
    try:
        dt = datetime.fromtimestamp(reset_ts)
        return f"{TR_DAYS[dt.weekday()]} {dt.strftime('%H:%M')}"
    except Exception:
        return "-"


def _parse_iso(s: str | None) -> float:
    if not s:
        return 0.0
    try:
        return datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp()
    except Exception:
        return 0.0


def fetch_claude_limit() -> dict[str, Any]:
    """Read-only fetch of Claude Code 5h and weekly utilization."""
    base = {
        "name": "Claude Code",
        "short": "Claude",
        "color": "#D97757",
        "p5": -1,
        "r5": "-",
        "pw": -1,
        "rw": "-",
    }
    cred_path = Path.home() / ".claude" / ".credentials.json"
    try:
        creds = json.loads(cred_path.read_text(encoding="utf-8"))
        oauth = creds.get("claudeAiOauth") or {}
        token = oauth.get("accessToken")
        if not token:
            return base
        req = urllib.request.Request(
            CLAUDE_USAGE_URL,
            headers={
                "Authorization": f"Bearer {token}",
                "anthropic-beta": "oauth-2025-04-20",
                "Content-Type": "application/json",
                "User-Agent": "clawd-ekran",
            },
        )
        with urllib.request.urlopen(req, timeout=8) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        five = data.get("five_hour") or {}
        week = data.get("seven_day") or {}
        if five.get("utilization") is not None:
            base["p5"] = int(round(float(five["utilization"])))
            base["r5"] = _fmt_countdown(_parse_iso(five.get("resets_at")))
        if week.get("utilization") is not None:
            base["pw"] = int(round(float(week["utilization"])))
            base["rw"] = _fmt_week_reset(_parse_iso(week.get("resets_at")))
    except Exception:
        pass
    return base


def fetch_codex_limit() -> dict[str, Any]:
    """Read latest Codex / ChatGPT rate_limits snapshot from ~/.codex/sessions."""
    base = {
        "name": "ChatGPT",
        "short": "GPT",
        "color": "#10A37F",
        "p5": -1,
        "r5": "-",
        "pw": -1,
        "rw": "-",
    }
    codex_dir = Path.home() / ".codex" / "sessions"
    if not codex_dir.is_dir():
        return base
    files = sorted(
        glob.glob(str(codex_dir / "**" / "*.jsonl"), recursive=True),
        key=lambda p: os.path.getmtime(p),
        reverse=True,
    )
    now = time.time()
    for fp in files[:10]:
        try:
            with open(fp, "r", encoding="utf-8", errors="ignore") as f:
                lines = f.readlines()
            for line in reversed(lines):
                if "rate_limits" not in line:
                    continue
                obj = json.loads(line)
                rl = obj.get("payload", {}).get("rate_limits") or obj.get("rate_limits")
                if not isinstance(rl, dict):
                    continue
                prim = rl.get("primary") or {}
                sec = rl.get("secondary") or {}
                if prim.get("used_percent") is not None:
                    r5 = float(prim.get("resets_at") or 0)
                    p5 = 0 if (r5 and r5 < now) else int(round(float(prim["used_percent"])))
                    base["p5"] = p5
                    base["r5"] = _fmt_countdown(r5)
                if sec.get("used_percent") is not None:
                    rw = float(sec.get("resets_at") or 0)
                    pw = 0 if (rw and rw < now) else int(round(float(sec["used_percent"])))
                    base["pw"] = pw
                    base["rw"] = _fmt_week_reset(rw)
                return base
        except Exception:
            continue
    return base


def load_manual_limits(manual_path: Path) -> dict[str, dict[str, Any]]:
    try:
        data = json.loads(manual_path.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except Exception:
        return {}


class QuotaCache:
    """Caches AI quota lookups so we poll Claude API at most once every 3 minutes."""

    def __init__(self, manual_path: Path, interval_sec: float = 180.0):
        self.manual_path = manual_path
        self.interval_sec = interval_sec
        self._last_fetch = 0.0
        self._cached: list[dict[str, Any]] = []

    def get_limits(self, force: bool = False) -> list[dict[str, Any]]:
        now = time.time()
        if not force and self._cached and (now - self._last_fetch) < self.interval_sec:
            return self._cached

        manual = load_manual_limits(self.manual_path)

        claude = fetch_claude_limit()
        if claude["p5"] < 0 and "claude" in manual:
            claude.update({k: v for k, v in manual["claude"].items() if v is not None})

        agy = {
            "name": "Antigravity",
            "short": "AGY",
            "color": "#60A5FA",
            "p5": -1,
            "r5": "manuel",
            "pw": -1,
            "rw": "-",
        }
        if "antigravity" in manual:
            agy.update({k: v for k, v in manual["antigravity"].items() if v is not None})

        gpt = fetch_codex_limit()
        if gpt["p5"] < 0 and "chatgpt" in manual:
            gpt.update({k: v for k, v in manual["chatgpt"].items() if v is not None})

        self._cached = [claude, agy, gpt]
        self._last_fetch = now
        return self._cached


if __name__ == "__main__":
    qc = QuotaCache(Path(__file__).with_name("limits_manual.json"))
    print(json.dumps(qc.get_limits(force=True), ensure_ascii=False, indent=2))
