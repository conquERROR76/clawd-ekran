"""Read-only T3 Code session & turn-completion monitor for ClawdPad.

Inspects ~/.t3/userdata/statev2.sqlite (WAL-safe, read-only URI mode) to:
  - Track active & recent T3 Code conversations (excluding subagent threads)
  - Detect pending user-input / approval requests (-> attention)
  - Detect when a conversation turn finishes (running -> completed, or fresh completed_at)
    and emit a completion event so ClawdPad alerts the user immediately.
"""
from __future__ import annotations

from datetime import datetime, timezone
import os
from pathlib import Path
import sqlite3
import time
from typing import Any


def _parse_iso_ts(raw: str | None) -> float:
    if not raw:
        return 0.0
    s = str(raw).strip()
    if not s:
        return 0.0
    try:
        if s.endswith("Z"):
            s = s[:-1] + "+00:00"
        return datetime.fromisoformat(s).timestamp()
    except Exception:
        return 0.0


def _default_db_path() -> Path:
    custom = os.environ.get("T3_USERDATA_DIR", "").strip()
    if custom:
        return Path(custom) / "statev2.sqlite"
    return Path.home() / ".t3" / "userdata" / "statev2.sqlite"


class T3CodeTracker:
    """Zero-config, read-only tracker for T3 Code conversations."""

    def __init__(self, db_path: Path | None = None):
        self.db_path = db_path or _default_db_path()
        self._last_sig: tuple[float, int, float, int] | None = None
        self._last_poll = 0.0
        self._cached_sessions: list[dict[str, Any]] = []
        self._seeded = False
        # thread_id -> (run_id, status)
        self._seen_runs: dict[str, tuple[str, str]] = {}
        self._alerted_runs: set[str] = set()

    def _file_sig(self) -> tuple[float, int, float, int] | None:
        try:
            if not self.db_path.is_file():
                return None
            st = self.db_path.stat()
            wal = self.db_path.with_name(self.db_path.name + "-wal")
            if wal.is_file():
                wst = wal.stat()
                return (st.st_mtime, st.st_size, wst.st_mtime, wst.st_size)
            return (st.st_mtime, st.st_size, 0.0, 0)
        except OSError:
            return None

    def poll(self, now: float | None = None) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
        """Return (sessions, newly_completed_events)."""
        now_ts = now if now is not None else time.time()
        if now_ts - self._last_poll < 1.0:
            return list(self._cached_sessions), []
        self._last_poll = now_ts

        sig = self._file_sig()
        if sig is None:
            self._cached_sessions = []
            return [], []

        if sig == self._last_sig and self._seeded:
            # Refresh elapsed/ago strings lightly without hitting SQLite
            return list(self._cached_sessions), []

        sessions: list[dict[str, Any]] = []
        done_events: list[dict[str, Any]] = []

        con = None
        try:
            uri = f"file:{self.db_path.as_posix()}?mode=ro"
            con = sqlite3.connect(uri, uri=True, timeout=0.25)
            cur = con.cursor()

            # Check pending runtime requests (user input / approval)
            pending_reqs: dict[str, str] = {}
            try:
                for tid, kind in cur.execute(
                    """
                    SELECT thread_id, kind
                    FROM orchestration_v2_projection_runtime_requests
                    WHERE resolved_at IS NULL AND status != 'resolved'
                    ORDER BY created_at DESC
                    LIMIT 10
                    """
                ).fetchall():
                    if tid and tid not in pending_reqs:
                        pending_reqs[str(tid)] = str(kind or "approval")
            except sqlite3.Error:
                pass

            # Query latest run per recent non-subagent, non-archived thread
            rows = cur.execute(
                """
                SELECT
                    t.thread_id,
                    t.title,
                    t.default_provider,
                    t.updated_at,
                    r.run_id,
                    r.status,
                    r.requested_at,
                    r.completed_at,
                    r.provider
                FROM orchestration_v2_projection_threads t
                LEFT JOIN orchestration_v2_projection_runs r
                  ON r.thread_id = t.thread_id
                 AND r.ordinal = (
                     SELECT MAX(r2.ordinal)
                     FROM orchestration_v2_projection_runs r2
                     WHERE r2.thread_id = t.thread_id
                 )
                WHERE t.deleted_at IS NULL
                  AND t.archived_at IS NULL
                  AND t.thread_id NOT LIKE 'thread:subagent:%'
                ORDER BY COALESCE(r.requested_at, t.updated_at) DESC
                LIMIT 10
                """
            ).fetchall()

            for row in rows:
                tid, title, def_prov, upd_at, run_id, run_status, req_at, comp_at, run_prov = row
                tid_s = str(tid or "")
                run_id_s = str(run_id or "")
                rstat = str(run_status or "").lower()
                title_s = str(title or "").strip() or "T3 Code"
                prov_s = str(run_prov or def_prov or "t3code").strip()

                req_ts = _parse_iso_ts(req_at) or _parse_iso_ts(upd_at)
                comp_ts = _parse_iso_ts(comp_at)
                upd_ts = max(req_ts, comp_ts, _parse_iso_ts(upd_at))
                age_sec = max(0, int(now_ts - upd_ts)) if upd_ts > 0 else 99999

                # Ignore stale threads older than 6 hours unless actively running
                if rstat != "running" and age_sec > 3600 * 6:
                    continue

                prev_run_id, prev_status = self._seen_runs.get(tid_s, ("", ""))

                # Detect completion transition
                if self._seeded and run_id_s and run_id_s not in self._alerted_runs:
                    transitioned_done = (prev_status == "running" and rstat == "completed")
                    fresh_done = (
                        rstat == "completed"
                        and comp_ts > 0
                        and (now_ts - comp_ts) <= 18.0
                        and prev_run_id != run_id_s
                    )
                    if transitioned_done or fresh_done:
                        self._alerted_runs.add(run_id_s)
                        dur_sec = max(1, int((comp_ts or now_ts) - (req_ts or now_ts)))
                        done_events.append({
                            "app": "t3code",
                            "thread_id": tid_s,
                            "project": title_s[:36],
                            "provider": prov_s,
                            "dur_sec": dur_sec,
                        })

                if run_id_s:
                    self._seen_runs[tid_s] = (run_id_s, rstat)
                    if not self._seeded and rstat == "completed":
                        self._alerted_runs.add(run_id_s)

                # Map status for ClawdPad UI
                if tid_s in pending_reqs:
                    st, st_lbl = "waiting", "Onay bekliyor"
                elif rstat == "running":
                    st, st_lbl = "working", "Çalışıyor"
                elif rstat == "completed":
                    st, st_lbl = "idle", "Tamamlandı"
                elif rstat in ("failed", "cancelled", "interrupted"):
                    st, st_lbl = "idle", "Durduruldu"
                else:
                    st, st_lbl = "idle", "Hazır"

                elapsed_sec = max(0, int((now_ts if rstat == "running" else (comp_ts or upd_ts)) - req_ts)) if req_ts > 0 else 0
                sessions.append({
                    "thread_id": tid_s,
                    "title": title_s,
                    "provider": prov_s,
                    "status": st,
                    "status_label": st_lbl,
                    "age_sec": age_sec,
                    "elapsed_sec": elapsed_sec,
                    "pending_kind": pending_reqs.get(tid_s, ""),
                })

            self._seeded = True
            self._last_sig = sig
            self._cached_sessions = sessions
        except sqlite3.Error:
            # Database momentarily busy or schema differs; return last cached snapshot safely
            return list(self._cached_sessions), []
        except Exception:
            return list(self._cached_sessions), []
        finally:
            if con is not None:
                try:
                    con.close()
                except Exception:
                    pass

        return list(sessions), done_events
