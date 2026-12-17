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
import subprocess
import threading
import time
from typing import Any
import urllib.request

CLAUDE_USAGE_URL = "https://api.anthropic.com/api/oauth/usage"
CREATE_NO_WINDOW = 0x08000000
TR_DAYS = ["Pzt", "Sal", "Çar", "Per", "Cum", "Cmt", "Paz"]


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
        "name": "Codex",
        "short": "Codex",
        "color": "#7FA7D9",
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
    """Caches AI quota lookups (Claude OAuth + automatic Antigravity `agy usage --json`)."""

    def __init__(self, manual_path: Path, interval_sec: float = 120.0):
        self.manual_path = manual_path
        self.interval_sec = interval_sec
        self._lock = threading.Lock()
        self._last_fetch = 0.0
        self._cached: list[dict[str, Any]] = []
        self._agy_live: dict[str, Any] | None = None
        self._agy_last = 0.0
        self._agy_busy = False

    def fetch_antigravity_now(self) -> dict[str, Any] | None:
        res = fetch_antigravity_usage()
        if res:
            with self._lock:
                self._agy_live = res
                self._agy_last = time.time()
        return res

    def get_antigravity(self, fallback_fn=None, force: bool = False) -> dict[str, Any]:
        now = time.time()
        if force:
            self.fetch_antigravity_now()
        else:
            with self._lock:
                need = (not self._agy_live) or ((now - self._agy_last) >= self.interval_sec)
                busy = self._agy_busy
                if need and not busy:
                    self._agy_busy = True
                    threading.Thread(target=self._refresh_agy_bg, name="clawd-agy-usage", daemon=True).start()
        with self._lock:
            if self._agy_live:
                # Recompute countdown strings dynamically from cached reset timestamps
                ag = dict(self._agy_live)
                ag["gem_wr"] = _fmt_countdown(ag.get("_gem_w_ts", 0)) if ag.get("_gem_w_ts") else ag.get("gem_wr", "-")
                ag["gem_5r"] = _fmt_countdown(ag.get("_gem_5_ts", 0)) if ag.get("_gem_5_ts") else ag.get("gem_5r", "-")
                ag["cg_wr"] = _fmt_countdown(ag.get("_cg_w_ts", 0)) if ag.get("_cg_w_ts") else ag.get("cg_wr", "-")
                ag["cg_5r"] = _fmt_countdown(ag.get("_cg_5_ts", 0)) if ag.get("_cg_5_ts") else ag.get("cg_5r", "-")
                return {k: v for k, v in ag.items() if not k.startswith("_")}
        if fallback_fn:
            return fallback_fn()
        return {"auto": False, "gem_w": 0, "gem_wr": "-", "gem_5": 0, "gem_5r": "-", "cg_w": 0, "cg_wr": "-", "cg_5": 0, "cg_5r": "-"}

    def _refresh_agy_bg(self) -> None:
        try:
            self.fetch_antigravity_now()
        finally:
            with self._lock:
                self._agy_busy = False

    def get_limits(self, force: bool = False) -> list[dict[str, Any]]:
        now = time.time()
        if not force and self._cached and (now - self._last_fetch) < self.interval_sec:
            return self._cached

        manual = load_manual_limits(self.manual_path)

        claude = fetch_claude_limit()
        if claude["p5"] < 0 and "claude" in manual:
            claude.update({k: v for k, v in manual["claude"].items() if v is not None})

        ag_live = self.get_antigravity(force=force)
        if ag_live.get("auto"):
            agy = {
                "name": "Antigravity",
                "short": "AGY",
                "color": "#60A5FA",
                "p5": max(0, min(100, 100 - int(ag_live["gem_5"]))),
                "r5": ag_live["gem_5r"],
                "pw": max(0, min(100, 100 - int(ag_live["gem_w"]))),
                "rw": ag_live["gem_wr"],
            }
        else:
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

        codex = fetch_codex_limit()
        if codex["p5"] < 0 and "codex" in manual:
            codex.update({k: v for k, v in manual["codex"].items() if v is not None})

        self._cached = [claude, agy, codex]
        self._last_fetch = now
        return self._cached


def fetch_antigravity_usage() -> dict[str, Any] | None:
    """Query local `agy usage --json` for live Gemini + Claude/GPT 5h & weekly quotas."""
    home_agy = str(Path.home() / "AppData" / "Local" / "Programs" / "Antigravity" / "bin" / "agy.cmd")
    for exe in ("agy", "agy.exe", home_agy):
        try:
            res = subprocess.run(
                [exe, "usage", "--json"],
                capture_output=True,
                text=True,
                timeout=12,
                creationflags=CREATE_NO_WINDOW,
            )
            if res.returncode != 0 or not res.stdout.strip():
                continue
            obj = json.loads(res.stdout)
            groups = ((obj.get("command") or {}).get("data") or {}).get("groups") or []
            buckets: dict[str, dict[str, Any]] = {}
            for grp in groups:
                for b in grp.get("buckets") or []:
                    bid = b.get("id")
                    if bid:
                        buckets[bid] = b
            if not buckets:
                continue

            def _pct(bid: str) -> int:
                b = buckets.get(bid) or {}
                frac = b.get("remaining_fraction")
                return max(0, min(100, int(round(float(frac) * 100)))) if frac is not None else 0

            def _ts(bid: str) -> float:
                b = buckets.get(bid) or {}
                return _parse_iso(b.get("reset_time"))

            gw_ts = _ts("gemini-weekly")
            g5_ts = _ts("gemini-5h")
            cw_ts = _ts("3p-weekly")
            c5_ts = _ts("3p-5h")
            return {
                "auto": True,
                "gem_w": _pct("gemini-weekly"),
                "gem_wr": _fmt_countdown(gw_ts),
                "_gem_w_ts": gw_ts,
                "gem_5": _pct("gemini-5h"),
                "gem_5r": _fmt_countdown(g5_ts),
                "_gem_5_ts": g5_ts,
                "cg_w": _pct("3p-weekly"),
                "cg_wr": _fmt_countdown(cw_ts),
                "_cg_w_ts": cw_ts,
                "cg_5": _pct("3p-5h"),
                "cg_5r": _fmt_countdown(c5_ts),
                "_cg_5_ts": c5_ts,
            }
        except Exception:
            continue
    return None


if __name__ == "__main__":
    qc = QuotaCache(Path(__file__).with_name("limits_manual.json"))
    print("LIMITS:", json.dumps(qc.get_limits(force=True), ensure_ascii=False, indent=2))
    print("ANTIGRAVITY:", json.dumps(qc.get_antigravity(force=True), ensure_ascii=False, indent=2))
