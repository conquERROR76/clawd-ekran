"""Small JPEG stream for USB CYD panels (landscape & portrait) and Multi-Engine AI Voice Assistant."""
from __future__ import annotations

import ctypes
import io
import os
from pathlib import Path
import random
import shutil
import subprocess
import threading
import time
from typing import Any, Callable
import webbrowser
from PIL import Image, ImageOps

HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW)
RADIO = "https://youtu.be/tRsQsTMvPNg"
PHOTOS = {"jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff"}
VIDEOS = {"mp4", "m4v", "mov", "avi", "webm", "mkv"}
SIZE = (320, 240)

VOICE_ENGINES: list[dict[str, str]] = [
    {"id": "handy", "label": "Handy (Yerel Offline)", "short": "Handy", "hint": "handy.exe --toggle-transcription"},
    {"id": "wispr", "label": "Wispr Flow PC", "short": "Wispr Flow", "hint": "Varsayılan kısayol: Ctrl+Win"},
    {"id": "windows", "label": "Windows Dikte (Win+H)", "short": "Win+H", "hint": "Kurulumsuz Windows sesli yazma"},
    {"id": "clawd_whisper", "label": "ClawdPad Dahili Whisper", "short": "Whisper", "hint": "Yerel kayıt + otomatik yapıştır"},
    {"id": "custom_hotkey", "label": "Özel Dikte Kısayolu", "short": "Özel Tuş", "hint": "Superwhisper / VoiceInk / vb."},
]

AI_TARGETS: list[dict[str, str]] = [
    {"id": "gemini", "label": "Google Gemini", "short": "Gemini", "url": "https://gemini.google.com/app", "match": "gemini"},
    {"id": "claude", "label": "Claude (Anthropic)", "short": "Claude", "url": "https://claude.ai/new", "match": "claude"},
    {"id": "chatgpt", "label": "ChatGPT (OpenAI)", "short": "ChatGPT", "url": "https://chatgpt.com/", "match": "chatgpt"},
    {"id": "perplexity", "label": "Perplexity AI", "short": "Perplexity", "url": "https://www.perplexity.ai/", "match": "perplexity"},
    {"id": "grok", "label": "Grok (xAI)", "short": "Grok", "url": "https://grok.com/", "match": "grok"},
    {"id": "deepseek", "label": "DeepSeek", "short": "DeepSeek", "url": "https://chat.deepseek.com/", "match": "deepseek"},
    {"id": "copilot", "label": "Microsoft Copilot", "short": "Copilot", "url": "https://copilot.microsoft.com/", "match": "copilot"},
    {"id": "mistral", "label": "Mistral Le Chat", "short": "Mistral", "url": "https://chat.mistral.ai/chat", "match": "mistral"},
    {"id": "poe", "label": "Poe", "short": "Poe", "url": "https://poe.com/", "match": "poe"},
    {"id": "meta", "label": "Meta AI", "short": "Meta AI", "url": "https://www.meta.ai/", "match": "meta"},
    {"id": "notebooklm", "label": "Google NotebookLM", "short": "NotebookLM", "url": "https://notebooklm.google.com/", "match": "notebooklm"},
    {"id": "aistudio", "label": "Google AI Studio", "short": "AI Studio", "url": "https://aistudio.google.com/prompts/new_chat", "match": "ai studio"},
    {"id": "qwen", "label": "Qwen Chat", "short": "Qwen", "url": "https://chat.qwen.ai/", "match": "qwen"},
    {"id": "kimi", "label": "Kimi AI", "short": "Kimi", "url": "https://kimi.moonshot.cn/", "match": "kimi"},
    {"id": "phind", "label": "Phind", "short": "Phind", "url": "https://www.phind.com/", "match": "phind"},
    {"id": "you", "label": "You.com", "short": "You.com", "url": "https://you.com/", "match": "you.com"},
    {"id": "huggingchat", "label": "HuggingChat", "short": "HuggingChat", "url": "https://huggingface.co/chat/", "match": "huggingchat"},
    {"id": "custom", "label": "Özel AI URL", "short": "Özel AI", "url": "", "match": ""},
]

_ENGINE_MAP = {e["id"]: e for e in VOICE_ENGINES}
_AI_MAP = {a["id"]: a for a in AI_TARGETS}

_VK_TABLE: dict[str, int] = {
    "ctrl": 0x11, "control": 0x11, "lctrl": 0xA2, "rctrl": 0xA3,
    "alt": 0x12, "lalt": 0xA4, "ralt": 0xA5,
    "shift": 0x10, "lshift": 0xA0, "rshift": 0xA1,
    "win": 0x5B, "lwin": 0x5B, "meta": 0x5B, "super": 0x5B,
    "space": 0x20, "enter": 0x0D, "return": 0x0D, "tab": 0x09, "esc": 0x1B,
    "f1": 0x70, "f2": 0x71, "f3": 0x72, "f4": 0x73, "f5": 0x74, "f6": 0x75,
    "f7": 0x76, "f8": 0x77, "f9": 0x78, "f10": 0x79, "f11": 0x7A, "f12": 0x7B,
}


def send_hotkey_combo(combo: str) -> bool:
    """Press and release a hotkey combo like 'win+h', 'ctrl+win', 'ctrl+shift+space'."""
    parts = [p.strip().lower() for p in str(combo or "").replace(" ", "").split("+") if p.strip()]
    vks: list[int] = []
    for p in parts:
        if p in _VK_TABLE:
            vks.append(_VK_TABLE[p])
        elif len(p) == 1 and p.isalnum():
            vks.append(ord(p.upper()))
    if not vks:
        return False
    user32 = ctypes.windll.user32
    KEYEVENTF_KEYUP = 0x0002
    for vk in vks:
        user32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.025)
    time.sleep(0.06)
    for vk in reversed(vks):
        user32.keybd_event(vk, 0, KEYEVENTF_KEYUP, 0)
        time.sleep(0.02)
    return True


def _target_size(cfg: dict[str, Any]) -> tuple[int, int]:
    orient = str(cfg.get("orientation") or "landscape").lower()
    return (240, 320) if orient in ("portrait", "portrait_inv") else (320, 240)


def playlist(cfg):
    root = Path(cfg["folder"])
    if not cfg["folder"] or not root.is_dir():
        return []
    allowed = {e.strip().lower().lstrip(".") for e in cfg["ext"].split(",")}
    allowed &= {"photo": PHOTOS, "video": VIDEOS}.get(cfg["kind"], PHOTOS | VIDEOS)
    entries = root.rglob("*") if cfg["recursive"] else root.iterdir()
    files = sorted(p for p in entries if p.suffix.lower()[1:] in allowed and p.is_file())
    if cfg["shuffle"]:
        random.shuffle(files)
    return files


def encode(im):
    for quality in (80, 64, 48, 32, 20):
        out = io.BytesIO()
        im.save(out, "JPEG", quality=quality)
        if out.tell() <= 18000:
            return out.getvalue()
    raise ValueError("JPEG too large")


def photo(path, fit, size=SIZE):
    with Image.open(path) as src:
        src.draft("RGB", (640, 480))
        im = ImageOps.exif_transpose(src).convert("RGB")
        return (ImageOps.fit if fit == "cover" else ImageOps.pad)(im, size)


def video(source, fit, size=SIZE):
    w, h = size
    live = source == RADIO
    if live:
        source = subprocess.check_output(
            ["yt-dlp", "--no-playlist", "-f", "bestvideo[acodec=none][height<=480]", "-g", RADIO],
            timeout=22, stderr=subprocess.DEVNULL, **HIDDEN).decode().strip()
    scale = (f"increase,crop={w}:{h}" if fit == "cover" else f"decrease,pad={w}:{h}:(ow-iw)/2:(oh-ih)/2")
    args = ["ffmpeg", "-nostdin", "-loglevel", "error"]
    if live:
        args += ["-rw_timeout", "8000000"]
    args += ["-i", str(source), "-an", "-sn", "-vf",
             f"fps=4,scale={w}:{h}:force_original_aspect_ratio=" + scale,
             "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"]
    proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, **HIDDEN)
    try:
        frame_bytes = w * h * 3
        while True:
            data = proc.stdout.read(frame_bytes)
            if len(data) != frame_bytes:
                break
            yield Image.frombytes("RGB", size, data)
    finally:
        if proc.poll() is None:
            proc.terminate()
        proc.stdout.close()
        proc.wait()


class PadMedia:
    def __init__(self, send, config):
        self.send, self.config = send, config
        self.mode = ""
        self.deadline = 0
        self.advance = threading.Event()
        threading.Thread(target=self.run, daemon=True, name="pad-gallery").start()

    def select(self, mode):
        if self.mode != mode:
            self.advance.set()
        self.mode = mode
        self.deadline = time.monotonic() + 8

    def active(self, mode):
        return self.mode == mode and time.monotonic() < self.deadline and not self.advance.is_set()

    def show(self, mode, im):
        if self.active(mode):
            self.send(mode, encode(im))

    def run(self):
        previous = None
        while True:
            mode = self.mode
            self.advance.clear()
            if mode not in ("radio", "frame") or not self.active(mode):
                previous = None
                time.sleep(.12)
                continue
            try:
                full_cfg = self.config()
                cfg = full_cfg["frame"]
                sz = _target_size(full_cfg)
                files = [RADIO] if mode == "radio" else playlist(cfg)
                for path in files:
                    cur_full = self.config()
                    if self.mode != mode or cur_full["frame"] != cfg or _target_size(cur_full) != sz:
                        break
                    self.advance.clear()
                    if not self.active(mode):
                        break
                    try:
                        if mode == "radio" or path.suffix.lower()[1:] in VIDEOS:
                            start = None
                            for i, im in enumerate(video(path, cfg["fit"], size=sz)):
                                if not self.active(mode) or (i % 8 == 0 and (self.config()["frame"] != cfg or _target_size(self.config()) != sz)):
                                    break
                                now = time.monotonic()
                                if start is None:
                                    start = now
                                delay = start + i/4 - now
                                if delay < -.24:
                                    continue
                                self.advance.wait(max(0, delay))
                                self.show(mode, im)
                            previous = None
                        else:
                            im = photo(path, cfg["fit"], size=sz)
                            if previous and previous.size == im.size and cfg["effect"] != "cut":
                                sw = sz[0] // 4
                                for k in range(1, 4):
                                    if cfg["effect"] == "slide":
                                        step = Image.new("RGB", sz)
                                        step.paste(previous, (-sw*k, 0))
                                        step.paste(im, (sz[0]-sw*k, 0))
                                    else:
                                        step = Image.blend(previous, im, k/4)
                                    self.show(mode, step)
                            previous = im
                            end = time.monotonic() + cfg["seconds"]
                            while self.active(mode) and self.config()["frame"] == cfg and _target_size(self.config()) == sz:
                                self.show(mode, im)
                                if self.advance.wait(min(4, max(0, end-time.monotonic()))) or time.monotonic() >= end:
                                    break
                    except Exception as exc:
                        print("[gallery]", type(exc).__name__)
                        self.advance.wait(1)
                self.advance.wait(2 if not files or mode == "radio" else .05)
            except Exception as exc:
                print("[gallery]", type(exc).__name__)
                time.sleep(2)


def find_app(name, *relatives):
    found = shutil.which(name)
    if found:
        return found
    for rel in relatives:
        for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramFiles(x86)"):
            path = Path(os.getenv(key, "")) / rel
            if path.is_file():
                return str(path)
    raise FileNotFoundError(name)


def _fg_window_title() -> str:
    user = ctypes.windll.user32
    buf = ctypes.create_unicode_buffer(512)
    user.GetWindowTextW(user.GetForegroundWindow(), buf, len(buf))
    return buf.value or ""


def _open_ai_url(url: str, browser: str = "auto") -> None:
    b = str(browser or "auto").lower().strip()
    candidates = {
        "chrome": ("chrome.exe", "Google/Chrome/Application/chrome.exe"),
        "edge": ("msedge.exe", "Microsoft/Edge/Application/msedge.exe"),
        "brave": ("brave.exe", "BraveSoftware/Brave-Browser/Application/brave.exe"),
        "firefox": ("firefox.exe", "Mozilla Firefox/firefox.exe"),
    }
    if b in candidates:
        try:
            exe = find_app(*candidates[b])
            flag = "--new-tab" if b != "firefox" else "-new-tab"
            subprocess.Popen([exe, flag, url], **HIDDEN)
            return
        except FileNotFoundError:
            pass
    if b == "auto":
        for key in ("chrome", "edge", "brave"):
            try:
                exe = find_app(*candidates[key])
                subprocess.Popen([exe, "--new-tab", url], **HIDDEN)
                return
            except FileNotFoundError:
                continue
    webbrowser.open(url, new=2)


def _is_process_running(exe_name: str) -> bool:
    try:
        out = subprocess.check_output(
            ["tasklist", "/FI", f"IMAGENAME eq {exe_name}", "/NH"], **HIDDEN
        ).lower()
        return exe_name.lower().encode() in out
    except Exception:
        return False


def _ensure_wispr_running() -> bool:
    for pname in ("Wispr Flow.exe", "WisprFlow.exe"):
        if _is_process_running(pname):
            return True
    try:
        app = find_app(
            "Wispr Flow.exe",
            "Wispr Flow/Wispr Flow.exe",
            "Programs/Wispr Flow/Wispr Flow.exe",
            "WisprFlow/WisprFlow.exe",
        )
        subprocess.Popen([app], **HIDDEN)
        time.sleep(1.5)
        return True
    except FileNotFoundError:
        return False


class Assistant:
    """Multi-engine voice assistant -> any AI chat website."""

    def __init__(
        self,
        send: Callable[[str], Any],
        wake: Callable[[], Any],
        get_config: Callable[[], dict[str, Any]] | None = None,
        voice_rec: Any = None,
    ):
        self.send = send
        self.wake = wake
        self.get_config = get_config
        self.voice_rec = voice_rec
        self.listening = False
        self.lock = threading.Lock()

    def _ast_cfg(self) -> dict[str, Any]:
        cfg = self.get_config() if self.get_config else {}
        ast = cfg.get("assistant") if isinstance(cfg, dict) else {}
        if not isinstance(ast, dict):
            ast = {}
        return {
            "engine": str(ast.get("engine") or "handy").strip().lower(),
            "ai_target": str(ast.get("ai_target") or "gemini").strip().lower(),
            "custom_url": str(ast.get("custom_url") or "").strip(),
            "browser": str(ast.get("browser") or "auto").strip().lower(),
            "hotkey": str(ast.get("hotkey") or "ctrl+win").strip().lower(),
        }

    def get_display_payload(self) -> dict[str, str]:
        ac = self._ast_cfg()
        ai = _AI_MAP.get(ac["ai_target"], _AI_MAP["gemini"])
        eng = _ENGINE_MAP.get(ac["engine"], _ENGINE_MAP["handy"])
        ai_short = ai["short"]
        eng_short = eng["short"]
        if ac["engine"] == "wispr":
            sub = f"Wispr Flow · {ac['hotkey'].upper()}"
        elif ac["engine"] == "windows":
            sub = f"{ai_short} · Win+H Dikte"
        elif ac["engine"] == "clawd_whisper":
            sub = f"{ai_short} · Dahili Whisper"
        elif ac["engine"] == "custom_hotkey":
            sub = f"{ai_short} · {ac['hotkey'].upper()}"
        else:
            sub = f"{ai_short} · Handy Dikte"
        return {
            "title": f"{ai_short} / {eng_short}",
            "sub": sub[:32],
            "engine": ac["engine"],
            "ai_target": ac["ai_target"],
        }

    def _resolve_target(self, ac: dict[str, Any]) -> tuple[str, str, str]:
        ai = _AI_MAP.get(ac["ai_target"], _AI_MAP["gemini"])
        if ac["ai_target"] == "custom":
            url = ac["custom_url"] or "https://gemini.google.com/app"
            return url, "", "Özel AI"
        return ai["url"], ai["match"], ai["short"]

    def _wait_for_ai_window(self, match_kw: str, timeout_sec: float = 4.5) -> bool:
        if not match_kw:
            time.sleep(1.2)
            return True
        deadline = time.monotonic() + timeout_sec
        kw = match_kw.lower()
        while time.monotonic() < deadline:
            if kw in _fg_window_title().lower():
                return True
            time.sleep(0.12)
        return False

    def toggle(self):
        if not self.lock.acquire(False):
            return
        try:
            ac = self._ast_cfg()
            engine = ac["engine"]
            url, match_kw, ai_short = self._resolve_target(ac)

            # Engine 4: ClawdPad built-in local Faster-Whisper -> auto paste
            if engine == "clawd_whisper":
                if not self.voice_rec:
                    self.send("toast:Dahili Whisper hazir degil")
                    return
                if not self.listening:
                    _open_ai_url(url, ac["browser"])
                    res = self.voice_rec.start()
                    if res in ("started", "already_rec"):
                        self.listening = True
                        self.wake()
                    else:
                        self.send("toast:Mikrofon baslatilamadi")
                else:
                    self.voice_rec.stop()
                    self.listening = False
                    self.wake()
                    # Wait briefly in background for transcription then paste to clipboard + Ctrl+V
                    def _paste_when_ready():
                        for _ in range(90):
                            st = self.voice_rec.status()
                            if st.get("state") != "stt":
                                txt = str(st.get("text") or "").strip()
                                if txt and txt != "(Sessiz kayıt)":
                                    from clipboard_mgr import write_clipboard_text
                                    write_clipboard_text(txt)
                                    time.sleep(0.15)
                                    send_hotkey_combo("ctrl+v")
                                    self.send(f"toast:{ai_short}'a yapistirildi")
                                break
                            time.sleep(0.25)
                    threading.Thread(target=_paste_when_ready, daemon=True).start()
                return

            # When starting dictation: open target AI site in browser
            if not self.listening:
                if engine == "handy":
                    app = find_app("handy.exe", "Handy/handy.exe")
                    running = _is_process_running("handy.exe")
                    if not running:
                        subprocess.Popen([app, "--start-hidden"], **HIDDEN)
                    _open_ai_url(url, ac["browser"])
                    if not running:
                        time.sleep(1.6)
                    self._wait_for_ai_window(match_kw, timeout_sec=5.0)
                    subprocess.Popen([app, "--toggle-transcription"], **HIDDEN)
                elif engine == "wispr":
                    _ensure_wispr_running()
                    _open_ai_url(url, ac["browser"])
                    self._wait_for_ai_window(match_kw, timeout_sec=4.5)
                    time.sleep(0.25)
                    send_hotkey_combo(ac["hotkey"] or "ctrl+win")
                elif engine == "windows":
                    _open_ai_url(url, ac["browser"])
                    self._wait_for_ai_window(match_kw, timeout_sec=4.5)
                    time.sleep(0.3)
                    send_hotkey_combo("win+h")
                elif engine == "custom_hotkey":
                    _open_ai_url(url, ac["browser"])
                    self._wait_for_ai_window(match_kw, timeout_sec=4.5)
                    time.sleep(0.25)
                    send_hotkey_combo(ac["hotkey"] or "ctrl+shift+space")
                self.listening = True
                self.wake()
            else:
                # Stop dictation
                if engine == "handy":
                    app = find_app("handy.exe", "Handy/handy.exe")
                    subprocess.Popen([app, "--toggle-transcription"], **HIDDEN)
                elif engine == "wispr":
                    send_hotkey_combo(ac["hotkey"] or "ctrl+win")
                elif engine == "windows":
                    send_hotkey_combo("win+h")
                elif engine == "custom_hotkey":
                    send_hotkey_combo(ac["hotkey"] or "ctrl+shift+space")
                self.listening = False
                self.wake()
        except FileNotFoundError:
            self.send("toast:Ses motoru bulunamadi")
            self.listening = False
            self.wake()
        except OSError:
            self.send("toast:Asistan baslatilamadi")
            self.listening = False
            self.wake()
        finally:
            self.lock.release()
