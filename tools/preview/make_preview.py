#!/usr/bin/env python3
"""Make preview.mp4, the 60-second video of the Cartridge Store page.

The pictures come from the real source of PRG32-OS, run by film.c on the test
harness; the network, the card and the console's slots are stand-ins there.
The web page and the Store's catalog are real and are fetched once into
build/preview. Needs cc, curl, ffmpeg and Pillow, and a PRG32 checkout (../PRG32 or
PRG32_REPO).

Usage: tools/preview/make_preview.py [OUT.mp4]     (default assets/preview.mp4)
"""
import array
import json
import math
import os
import subprocess
import sys
import wave
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
SDK = Path(os.environ.get("PRG32_REPO", ROOT.parent / "PRG32"))
WORK = ROOT / "build" / "preview"
W, H, SCALE, STRIP, FPS, RATE = 320, 200, 3, 96, 30, 44100
SOURCES = {
    "site.html": "https://riscv-prg32.github.io/website/",
    "games1.json": "https://store.prg32.uniparthenope.it/api/games?limit=6&page=1",
    "games2.json": "https://store.prg32.uniparthenope.it/api/games?limit=6&page=2",
    "games.json": "https://store.prg32.uniparthenope.it/api/games?limit=100",
}
# The stored cartridges of the film (tests/host/host.c) and their games.
STORED = {
    "the-nuthacker": "the-nuthacker", "drumfight-napoli97": "drumfight-napoli97",
    "FairWind-napoli97": "fairwind-napoli97", "Skipass Madness": "skipass-madness-after-christmas",
    "OutBun-napoli97": "outbun-napoli97", "spiriti": "spiriti-napoli97", "Pompeii": "pompeii",
    "Soccer": "sensational-soccer", "Breakout": "breakout",
}
ICON = "https://store.prg32.uniparthenope.it/api/games/%s/icon"
CAPTIONS = [
    ("PRG32-OS", "A graphical desktop for the PRG32 RISC-V console"),
    ("Cartridges", "Browse, inspect and run what the console stores"),
    ("Windows", "Move, resize, maximize and minimize them"),
    ("Teletext", "Read text-oriented web sites in forty columns"),
    ("Cartridge Store", "Find a game and install it over the network"),
    ("SD Card", "Open documents and pictures, run cartridges"),
    ("Programs", "Paint, Notepad, Calculator, Clock, Puzzle"),
    ("PRG32-OS", "Recorded from the program itself, on a computer"),
]


def font(size, bold=False):
    names = ["Helvetica.ttc", "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"]
    for name in names:
        try:
            return ImageFont.truetype(name, size, index=1 if bold and name.endswith("ttc") else 0)
        except OSError:
            pass
    return ImageFont.load_default(size)


def strip(title, line):
    image = Image.new("RGB", (W * SCALE, STRIP), (0, 0, 102))
    draw = ImageDraw.Draw(image)
    draw.rectangle((0, 0, W * SCALE, 3), fill=(0, 102, 204))
    draw.text((30, 48), title, font=font(34, True), fill=(255, 238, 102), anchor="lm")
    draw.text((W * SCALE - 30, 48), line, font=font(24), fill="white", anchor="rm")
    return image.tobytes()


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "assets" / "preview.mp4")
    WORK.mkdir(parents=True, exist_ok=True)
    for name, url in SOURCES.items():
        if not (WORK / name).exists():
            subprocess.run(["curl", "-fsSL", "-m", "30", "-o", WORK / name, url], check=True)
    (WORK / "icons").mkdir(exist_ok=True)
    for game in json.loads((WORK / "games.json").read_text())["games"]:
        icon = WORK / "icons" / Path(game["id"]).name
        if not icon.exists():
            subprocess.run(["curl", "-fsSL", "-m", "30", "-o", icon, ICON % game["id"]], check=True)
        for name, game_id in STORED.items():
            if game["id"].endswith("." + game_id):
                (WORK / "icons" / name).write_bytes(icon.read_bytes())
    film = WORK / "film"
    subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wno-unused-function", "-Wno-unused-variable",
                    f"-I{SDK}/components/prg32/include", f"-I{SDK}/components/prg32_audio/include",
                    "-o", film, ROOT / "tools/preview/film.c"], check=True)
    data = subprocess.run([film, *(WORK / name for name in list(SOURCES)[:3]), WORK / "icons"], check=True, stdout=subprocess.PIPE).stdout
    size = 3 + W * H * 2
    count = len(data) // size
    if count != 60 * FPS or len(data) % size:
        raise SystemExit(f"{count} frames, not {60 * FPS}")
    # The interface's own beeps, as soft square waves.
    sound = array.array("h", bytes(2 * 60 * RATE))
    for i in range(count):
        _, note, length = data[i * size:i * size + 3]
        if note:
            step, n = 440 * 2 ** ((note - 69) / 12) / RATE, length * RATE // 100
            for k in range(min(n, len(sound) - i * RATE // FPS)):
                level = 2600 * min(1, (n - k) / 400)
                sound[i * RATE // FPS + k] = int(math.copysign(level, 0.5 - k * step % 1))
    with wave.open(str(WORK / "beeps.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(sound.tobytes())
    strips = [strip(*c) for c in CAPTIONS]
    encoder = subprocess.Popen(
        ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W * SCALE}x{H * SCALE + STRIP}",
         "-r", str(FPS), "-i", "-", "-i", WORK / "beeps.wav", "-c:v", "libx264", "-preset", "medium", "-crf", "20",
         "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "96k", "-movflags", "+faststart", "-t", "60", out],
        stdin=subprocess.PIPE)
    last, picture = None, b""
    for i in range(count):
        raw = data[i * size + 3:(i + 1) * size]
        if raw != last:
            # BGR;16 is what Pillow calls little-endian RGB565.
            picture = (Image.frombytes("RGB", (W, H), raw, "raw", "BGR;16")
                       .resize((W * SCALE, H * SCALE), Image.Resampling.NEAREST).tobytes())
            last = raw
        encoder.stdin.write(picture + strips[data[i * size]])
    encoder.stdin.close()
    if encoder.wait():
        raise SystemExit("ffmpeg failed")
    print(out, out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
