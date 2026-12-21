"""One-tap Voice Idea Recorder -> Local Faster-Whisper -> Markdown Note.

Zero external recording dependencies: uses Win32 winmm.dll mciSendStringW
to capture 16kHz / 16-bit / mono PCM WAV from the default microphone, then
transcribes locally using a Whisper model from CLAWDPAD_WHISPER_DIR or local cache.
"""
from __future__ import annotations

import argparse
import ctypes
from datetime import datetime
import importlib.util
import os
from pathlib import Path
import threading
import time
from typing import Any
import wave

DEFAULT_VOICE_DIR = Path.home() / "Documents" / "ClawdPad_Sesli_Notlar"
_WHISPER_ENV = os.environ.get("CLAWDPAD_WHISPER_DIR", "").strip()

_winmm = ctypes.windll.winmm
_mci_lock = threading.Lock()


def _mci(cmd: str) -> int:
    with _mci_lock:
        buf = ctypes.create_unicode_buffer(256)
        return int(_winmm.mciSendStringW(cmd, buf, len(buf), 0))


def _add_cuda_dlls() -> None:
    spec = importlib.util.find_spec("nvidia")
    if not spec or not spec.submodule_search_locations:
        return
    for root in spec.submodule_search_locations:
        for bin_dir in Path(root).glob("*/bin"):
            try:
                os.add_dll_directory(str(bin_dir))
            except Exception:
                pass
            os.environ["PATH"] = str(bin_dir) + os.pathsep + os.environ.get("PATH", "")


def find_local_whisper_model() -> Path | None:
    if _WHISPER_ENV:
        ep = Path(_WHISPER_ENV)
        if (ep / "model.bin").exists():
            return ep
    cache_w = Path.home() / ".cache" / "clawdpad" / "whisper"
    if cache_w.is_dir():
        if (cache_w / "model.bin").exists():
            return cache_w
        for child in cache_w.iterdir():
            if (child / "model.bin").exists():
                return child
    hf_home = os.environ.get("HF_HOME", "").strip()
    hub_roots = [Path(hf_home) / "hub"] if hf_home else []
    hub_roots.append(Path.home() / ".cache" / "huggingface" / "hub")
    for hub in hub_roots:
        if hub.is_dir():
            for pat in (
                "models--Systran--faster-whisper-small",
                "models--Systran--faster-whisper-medium",
                "models--mobiuslabsgmbh--faster-whisper-large-v3-turbo",
            ):
                snap = hub / pat / "snapshots"
                if snap.is_dir():
                    for child in snap.iterdir():
                        if (child / "model.bin").exists():
                            return child
    return None


class _ModelHolder:
    def __init__(self):
        self._lock = threading.Lock()
        self._model = None
        self._model_name = ""

    def get(self):
        with self._lock:
            if self._model is not None:
                return self._model, self._model_name
            _add_cuda_dlls()
            from faster_whisper import WhisperModel  # type: ignore

            mpath = find_local_whisper_model()
            if not mpath:
                raise FileNotFoundError("Yerel Whisper modeli bulunamadı (CLAWDPAD_WHISPER_DIR veya ~/.cache/clawdpad/whisper)")
            try:
                self._model = WhisperModel(str(mpath), device="cuda", compute_type="float16", local_files_only=True)
            except Exception:
                self._model = WhisperModel(str(mpath), device="cpu", compute_type="int8", local_files_only=True)
            self._model_name = mpath.name
            return self._model, self._model_name


_MODEL = _ModelHolder()


def transcribe_wav(wav_path: Path, lang: str = "tr") -> tuple[str, str]:
    try:
        import numpy as np
        model, mname = _MODEL.get()
        with wave.open(str(wav_path), "rb") as wf:
            raw = wf.readframes(wf.getnframes())
        audio = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
        segments, _info = model.transcribe(
            audio,
            language=lang,
            vad_filter=True,
            beam_size=3,
        )
        text = " ".join(s.text.strip() for s in segments if s.text.strip()).strip()
        return text, mname
    except ImportError:
        # When running from frozen portable EXE without bundled faster_whisper,
        # delegate transcription cleanly to host Python if available.
        import subprocess
        script = Path(__file__).resolve()
        if script.exists():
            res = subprocess.run(
                ["python", str(script), "--transcribe-wav", str(wav_path)],
                capture_output=True, text=True, timeout=90,
                creationflags=0x08000000,
            )
            if res.returncode == 0:
                return res.stdout.strip(), "host-whisper"
        raise RuntimeError("Yerel faster-whisper bulunamadı")


def write_voice_markdown(out_dir: Path, wav_path: Path, text: str, duration_sec: int, model_name: str) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    now = datetime.now()
    md_path = out_dir / f"{now:%Y-%m-%d_%H-%M-%S}_Sesli-Not.md"
    body = text if text else "(Ses algılanamadı / sessiz kayıt)"
    content = (
        f"# Sesli Not — {now:%d.%m.%Y %H:%M:%S}\n\n"
        f"- **Kaynak:** ClawdPad (`ESP32 CYD`)\n"
        f"- **Süre:** {duration_sec} sn\n"
        f"- **Model:** `{model_name}`\n"
        f"- **Ses Kaydı:** `{wav_path}`\n\n"
        f"## Deşifre\n\n{body}\n"
    )
    md_path.write_text(content, encoding="utf-8")
    return md_path


def list_recent_notes(out_dir: Path, limit: int = 12) -> list[dict[str, str]]:
    if not out_dir.is_dir():
        return []
    files = sorted(out_dir.glob("*.md"), key=lambda p: p.stat().st_mtime, reverse=True)
    rows: list[dict[str, str]] = []
    for fp in files[:limit]:
        try:
            raw = fp.read_text(encoding="utf-8", errors="ignore")
            ts_lbl = fp.name[11:16].replace("-", ":") if len(fp.name) >= 16 else ""
            body = ""
            if "## Deşifre" in raw:
                body = raw.split("## Deşifre", 1)[1].strip()
            else:
                body = raw.strip()
            body = " ".join(body.split())[:34] or fp.stem
            rows.append({"t": ts_lbl, "txt": body})
        except Exception:
            continue
    return rows


class VoiceNoteRecorder:
    """Thread-safe MCI microphone recorder + background Whisper transcriber."""

    def __init__(self, get_out_dir=None, on_change=None):
        self.get_out_dir = get_out_dir or (lambda: DEFAULT_VOICE_DIR)
        self.on_change = on_change
        self._lock = threading.RLock()
        self._state = "idle"  # idle | rec | stt | done | err
        self._alias = "clawd_mic"
        self._started_at = 0.0
        self._wav_path: Path | None = None
        self._last_text = ""
        self._last_file = ""
        self._done_until = 0.0
        self._err = ""
        self._scroll = 0
        self._notes_cache: list[dict[str, str]] = []
        self._notes_ts = 0.0

    def _notify(self) -> None:
        if self.on_change:
            try:
                self.on_change()
            except Exception:
                pass

    def start(self) -> str:
        with self._lock:
            if self._state == "rec":
                return "already_rec"
            if self._state == "stt":
                return "busy"
            return "started" if self._start_locked() else "error"

    def stop(self) -> str:
        with self._lock:
            if self._state != "rec":
                return "not_recording"
            self._stop_locked()
            return "stopping"

    def scroll_by(self, delta: int) -> int:
        with self._lock:
            self._refresh_notes_locked(force=True)
            max_sc = max(0, len(self._notes_cache) - 3)
            self._scroll = max(0, min(max_sc, self._scroll + delta))
            return self._scroll

    def _refresh_notes_locked(self, force: bool = False) -> None:
        now = time.time()
        if not force and (now - self._notes_ts) < 3.0 and self._notes_cache:
            return
        self._notes_ts = now
        self._notes_cache = list_recent_notes(Path(self.get_out_dir() or DEFAULT_VOICE_DIR))
        max_sc = max(0, len(self._notes_cache) - 3)
        if self._scroll > max_sc:
            self._scroll = max_sc

    def toggle(self) -> str:
        with self._lock:
            if self._state == "rec":
                self._stop_locked()
                return "stopping"
            if self._state == "stt":
                return "busy"
            ok = self._start_locked()
            return "started" if ok else "error"

    def _start_locked(self) -> bool:
        out_dir = Path(self.get_out_dir() or DEFAULT_VOICE_DIR)
        wav_dir = out_dir / "_wav"
        wav_dir.mkdir(parents=True, exist_ok=True)
        wav_path = wav_dir / f"{datetime.now():%Y-%m-%d_%H-%M-%S}_kayit.wav"
        # Run MCI lifecycle on a single dedicated Win32 thread so stop/save work from any caller
        self._stop_ev = threading.Event()
        ready_ev = threading.Event()
        ok_box = [False]
        started_ts = [time.time()]

        def _rec_thread() -> None:
            _mci(f"close {self._alias}")
            if _mci(f"open new Type waveaudio Alias {self._alias}") != 0:
                ready_ev.set()
                return
            _mci(f"set {self._alias} bitspersample 16 channels 1 samplespersec 16000 bytespersec 32000 alignment 2")
            if _mci(f"record {self._alias}") != 0:
                _mci(f"close {self._alias}")
                ready_ev.set()
                return
            started_ts[0] = time.time()
            ok_box[0] = True
            ready_ev.set()
            self._stop_ev.wait(timeout=300)
            _mci(f"stop {self._alias}")
            _mci(f'save {self._alias} "{wav_path}"')
            _mci(f"close {self._alias}")
            dur = max(1, int(round(time.time() - started_ts[0])))
            try:
                text, mname = transcribe_wav(wav_path)
                md = write_voice_markdown(out_dir, wav_path, text, dur, mname)
                with self._lock:
                    self._last_text = text or "(Sessiz kayıt)"
                    self._last_file = str(md)
                    self._state = "done"
                    self._done_until = time.time() + 6.0
                    self._scroll = 0
                    self._notes_ts = 0.0
                print(f"[voice] kaydedildi -> {md.name}: {self._last_text[:80]}")
            except Exception as e:
                with self._lock:
                    self._err = str(e)[:60]
                    self._state = "err"
                    self._done_until = time.time() + 5.0
                print(f"[voice] hata: {e}")
            self._notify()

        threading.Thread(target=_rec_thread, name="clawd-mic-mci", daemon=True).start()
        ready_ev.wait(timeout=3.0)
        if not ok_box[0]:
            self._state = "err"
            self._err = "Kayit baslatilamadi"
            self._done_until = time.time() + 4.0
            self._notify()
            return False
        self._wav_path = wav_path
        self._started_at = started_ts[0]
        self._state = "rec"
        self._err = ""
        self._notify()
        return True

    def _stop_locked(self) -> None:
        self._state = "stt"
        if hasattr(self, "_stop_ev"):
            self._stop_ev.set()
        self._notify()

    def status(self) -> dict[str, Any]:
        with self._lock:
            now = time.time()
            if self._state in ("done", "err") and now > self._done_until:
                self._state = "idle"
            self._refresh_notes_locked()
            el = int(now - self._started_at) if self._state == "rec" else 0
            win = self._notes_cache[self._scroll : self._scroll + 3]
            return {
                "state": self._state,
                "sec": el,
                "text": self._last_text[:90],
                "file": Path(self._last_file).name if self._last_file else "",
                "path": self._last_file,
                "err": self._err,
                "scroll": self._scroll,
                "total": len(self._notes_cache),
                "notes": win,
            }


def main() -> int:
    ap = argparse.ArgumentParser(description="ClawdPad Sesli Fikir Yakalayici")
    ap.add_argument("--test-sec", type=int, default=4, help="N saniye test kaydi al ve Whisper ile yaz")
    ap.add_argument("--out-dir", default=str(DEFAULT_VOICE_DIR))
    ap.add_argument("--transcribe-wav", default=None, help="Transcribe existing wav to stdout")
    args = ap.parse_args()

    if args.transcribe_wav:
        txt, _ = transcribe_wav(Path(args.transcribe_wav))
        print(txt)
        return 0

    out_dir = Path(args.out_dir)
    rec = VoiceNoteRecorder(get_out_dir=lambda: out_dir)
    print(f"[voice] Mikrofon kaydi basliyor ({args.test_sec} sn)...")
    if rec.toggle() != "started":
        print("[voice] HATA:", rec.status().get("err"))
        return 1
    time.sleep(max(1, args.test_sec))
    rec.toggle()
    while rec.status()["state"] == "stt":
        time.sleep(0.2)
    st = rec.status()
    print("[voice] Durum:", st)
    return 0 if st.get("path") else 1


if __name__ == "__main__":
    raise SystemExit(main())
