"""Small 320x240 JPEG stream for USB CYD panels and Handy integration."""
import ctypes
import io
import os
from pathlib import Path
import random
import shutil
import subprocess
import threading
import time
from PIL import Image, ImageOps

HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW)
RADIO = "https://youtu.be/tRsQsTMvPNg"
PHOTOS = {"jpg", "jpeg", "png", "bmp", "webp", "tif", "tiff"}
VIDEOS = {"mp4", "m4v", "mov", "avi", "webm", "mkv"}
SIZE = (320, 240)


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


def photo(path, fit):
    with Image.open(path) as src:
        src.draft("RGB", (640, 480))
        im = ImageOps.exif_transpose(src).convert("RGB")
        return (ImageOps.fit if fit == "cover" else ImageOps.pad)(im, SIZE)


def video(source, fit):
    # Request only the visual stream. No audio is decoded or forwarded.
    live = source == RADIO
    if live:
        source = subprocess.check_output(
            ["yt-dlp", "--no-playlist", "-f", "bestvideo[acodec=none][height<=480]", "-g", RADIO],
            timeout=22, stderr=subprocess.DEVNULL, **HIDDEN).decode().strip()
    scale = ("increase,crop=320:240" if fit == "cover" else "decrease,pad=320:240:(ow-iw)/2:(oh-ih)/2")
    args = ["ffmpeg", "-nostdin", "-loglevel", "error"]
    if live:
        args += ["-rw_timeout", "8000000"]
    args += ["-i", str(source), "-an", "-sn", "-vf",
             "fps=4,scale=320:240:force_original_aspect_ratio=" + scale,
             "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"]
    proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, **HIDDEN)
    try:
        while True:
            data = proc.stdout.read(320*240*3)
            if len(data) != 320*240*3:
                break
            yield Image.frombytes("RGB", SIZE, data)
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
                cfg = self.config()["frame"]
                files = [RADIO] if mode == "radio" else playlist(cfg)
                for path in files:
                    if self.mode != mode or self.config()["frame"] != cfg:
                        break
                    self.advance.clear()
                    if not self.active(mode):
                        break
                    try:
                        if mode == "radio" or path.suffix.lower()[1:] in VIDEOS:
                            start = None
                            for i, im in enumerate(video(path, cfg["fit"])):
                                if not self.active(mode) or (i % 8 == 0 and self.config()["frame"] != cfg):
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
                            im = photo(path, cfg["fit"])
                            if previous and cfg["effect"] != "cut":
                                for k in range(1, 4):
                                    if cfg["effect"] == "slide":
                                        step = Image.new("RGB", SIZE)
                                        step.paste(previous, (-80*k, 0))
                                        step.paste(im, (320-80*k, 0))
                                    else:
                                        step = Image.blend(previous, im, k/4)
                                    self.show(mode, step)
                            previous = im
                            end = time.monotonic() + cfg["seconds"]
                            while self.active(mode) and self.config()["frame"] == cfg:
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


def find_app(name, relative):
    found = shutil.which(name)
    if found:
        return found
    for key in ("LOCALAPPDATA", "ProgramFiles", "ProgramFiles(x86)"):
        path = Path(os.getenv(key, "")) / relative
        if path.is_file():
            return str(path)
    raise FileNotFoundError(name)


def gemini_active():
    user = ctypes.windll.user32
    buf = ctypes.create_unicode_buffer(512)
    user.GetWindowTextW(user.GetForegroundWindow(), buf, len(buf))
    return "Gemini" in buf.value and "Chrome" in buf.value


class Assistant:
    def __init__(self, send, wake):
        self.send, self.wake = send, wake
        self.listening = False
        self.lock = threading.Lock()

    def toggle(self):
        if not self.lock.acquire(False):
            return
        try:
            app = find_app("handy.exe", "Handy/handy.exe")
            if not self.listening:
                chrome = find_app("chrome.exe", "Google/Chrome/Application/chrome.exe")
                running = b"handy.exe" in subprocess.check_output(
                    ["tasklist", "/FI", "IMAGENAME eq handy.exe", "/NH"], **HIDDEN).lower()
                if not running:
                    subprocess.Popen([app, "--start-hidden"], **HIDDEN)
                subprocess.Popen([chrome, "--new-tab", "https://gemini.google.com/app"], **HIDDEN)
                if not running:
                    time.sleep(1.8)
                for _ in range(60):
                    if gemini_active():
                        break
                    time.sleep(.1)
            if not gemini_active():
                self.send("toast:Gemini sekmesini ac")
                return
            subprocess.Popen([app, "--toggle-transcription"], **HIDDEN)
            self.listening = not self.listening
            self.wake()
        except OSError:
            self.send("toast:Handy / Chrome eksik")
        finally:
            self.lock.release()
