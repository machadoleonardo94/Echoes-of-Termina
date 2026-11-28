#!/usr/bin/env python3
"""Convert the cue-sound masters into the raw PCM the device plays.

Why not MP3 on the card: the cue path writes samples straight into the I2S DMA and
has no decoder (docs/gesture-map-v3.md §8.6). A decoder there would fight the A2DP
sink in Bluetooth and the SD player in WiFi, so the card carries PCM.

Format, and why each value:

  44100 Hz   the A2DP sink's rate. A 16 kHz asset would play 2.75x fast on the
             borrowed Bluetooth wire, and the wire is where bt-paired and
             power-off are heard.
  mono       the writer duplicates the sample to both channels; stereo would only
             double the bytes.
  16-bit LE  what i2s_write takes.
  -6 dBFS    cues are MIXED into a live Bluetooth stream after volume control, so a
             hot cue clips against loud music. -6 dB peak leaves the transient.

Usage:
    python tools/make_cue_assets.py                 # all masters, into build/sounds
    python tools/make_cue_assets.py --out D:/sdcard # straight onto a mounted card
    python tools/make_cue_assets.py --check         # measure only, write nothing

The output tree is Echoes/Sounds/<voice>/<cue>.pcm, ready to copy to the card.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

# Asset filename stem -> cue name the firmware looks for. Keep in step with
# cue_asset_name() in src/services/audio_cues.h.
CUE_FILES = {
    "access point open": "ap-up",
    "bluetooth connected": "bt-paired",
    "disengaging": "standby",
    "standing by": "standby",
    "standby": "standby",  # the Silvio Santos pack says it plainly
    "low battery": "low-battery",
    "power off": "power-off",
    "wifi connected": "wifi-ok",
    "wifi connection failed": "wifi-fail",
    # Bench vocabulary: one run's start, its clean end, and the boot after a reset it
    # caused. Not user-facing, but the same conversion and the same packs.
    "stress test": "stress-start",
    "test clear": "stress-clear",
    "brownout detected": "brownout",
}


def cue_key(stem: str) -> str:
    """Normalise a filename stem for the table above.

    The packs disagree about separators — `Bluetooth_connected`, `Bluetooth connected`,
    `Low_battery`, `Low battery` — and none of that is worth renaming a master over, so
    underscores become spaces and the table is written the way a person would say it.
    """
    return " ".join(stem.replace("_", " ").split()).casefold()

# Files that are deliberately not a cue. They are skipped with a note rather than
# failing the run, so a pack can carry material before the firmware has a use for it.
# `[Demon King]Device connected` has no matching cue: the vocabulary has one "a phone
# connected" moment and this pack has two recordings for it, so the other one
# (Bluetooth_connected) is the one that plays.
IGNORED_STEMS = {
    "device connected",
}

# The card layout the firmware discovers: /Echoes/Messages/<pack>/<cue>.pcm. The pack
# directory is the pack's NAME, exactly as it should be spoken. There is deliberately no
# list of known packs here: the firmware lists whatever directories it finds, so the tool
# must accept whatever name a master carries, or the two disagree again.
SOUNDS_ROOT = Path("Echoes") / "Messages"

# Characters FAT will not take in a name. A pack called "Demon/King" becomes
# "Demon_King" rather than failing.
BAD_PATH_CHARS = re.compile(r'[\\/:*?"<>|]')
PACK_NAME_MAX = 31  # firmware stores it in a 32-byte buffer (CUE_VOICE_NAME_LEN)

TARGET_RATE = 44100
TARGET_PEAK_DB = -6.0
# The firmware's asset cap (CUE_ASSET_MAX_MS = 20000). A cue longer than this is cut
# mid-line on the device, which is the one thing worth failing loudly about: a recording
# that is 30 s long is a mistake, not a choice.
MAX_SECONDS = 19.5

NAME_RE = re.compile(r"^\[(?P<voice>[^\]]+)\]\s*(?P<stem>.+)$")


def voice_slug(name: str) -> str | None:
    """Pack name -> safe card directory.

    Not a lookup any more: any name is a valid pack, because the firmware lists the
    `Messages` directory instead of holding a roster. The only work here is making the
    name safe for FAT and short enough for the firmware's name buffer.
    """
    cleaned = BAD_PATH_CHARS.sub("_", " ".join(name.split())).strip().rstrip(".")
    if not cleaned:
        return None
    if len(cleaned) > PACK_NAME_MAX:
        print(f"note: pack name {cleaned!r} is truncated to {PACK_NAME_MAX} characters",
              file=sys.stderr)
        cleaned = cleaned[:PACK_NAME_MAX].rstrip()
    return cleaned


def run(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)}\n{proc.stderr.strip()}")
    return proc.stdout + proc.stderr


def probe(path: Path) -> dict:
    out = run([
        "ffprobe", "-v", "error",
        "-show_entries", "format=duration",
        "-show_entries", "stream=sample_rate,channels",
        "-of", "json", str(path),
    ])
    data = json.loads(out)
    stream = data["streams"][0]
    return {
        "duration": float(data["format"]["duration"]),
        "rate": int(stream["sample_rate"]),
        "channels": int(stream["channels"]),
    }


def peak_db(path: Path) -> float:
    """Peak level of the file, via ffmpeg's volumedetect (no ffmpeg-python needed)."""
    out = run([
        "ffmpeg", "-hide_banner", "-nostats", "-i", str(path),
        "-af", "volumedetect", "-f", "null", "-",
    ])
    match = re.search(r"max_volume:\s*(-?\d+(?:\.\d+)?) dB", out)
    if not match:
        raise RuntimeError(f"could not read the peak of {path.name}")
    return float(match.group(1))


def convert(src: Path, dst: Path, gain_db: float) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    run([
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
        "-i", str(src),
        "-af", f"volume={gain_db:.2f}dB",
        "-ac", "1", "-ar", str(TARGET_RATE),
        "-f", "s16le", "-acodec", "pcm_s16le",
        str(dst),
    ])


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", default="assets", help="directory holding the MP3 masters")
    ap.add_argument("--out", default="build/sounds", help="root to write Echoes/Messages/ into")
    ap.add_argument("--check", action="store_true", help="measure only, write nothing")
    args = ap.parse_args()

    if shutil.which("ffmpeg") is None or shutil.which("ffprobe") is None:
        print("ffmpeg/ffprobe not found on PATH", file=sys.stderr)
        return 2

    src_dir = Path(args.src)
    # Recursive: the masters are kept one folder per pack, and some also carry the
    # pack name in the filename. Either way of naming them is fine.
    masters = sorted(src_dir.rglob("*.mp3"))
    if not masters:
        print(f"no .mp3 masters in {src_dir}", file=sys.stderr)
        return 2

    out_root = Path(args.out) / SOUNDS_ROOT
    rows = []
    unknown = []
    ignored = []
    for master in masters:
        m = NAME_RE.match(master.stem)
        if m:
            voice, raw = m.group("voice").strip(), m.group("stem")
        else:
            # No [Voice] prefix: the folder it sits in names the pack.
            voice, raw = master.parent.name.strip(), master.stem
        stem = cue_key(raw)
        if stem in IGNORED_STEMS:
            ignored.append(master.name)
            continue
        cue = CUE_FILES.get(stem)
        pack = voice_slug(voice)
        if cue is None or pack is None:
            unknown.append(str(master.relative_to(src_dir)))
            continue

        info = probe(master)
        level = peak_db(master)
        gain = TARGET_PEAK_DB - level  # volumedetect's max_volume is already dBFS

        dst = out_root / pack / f"{cue}.pcm"
        if not args.check:
            convert(master, dst, gain)
            size = dst.stat().st_size
        else:
            size = int(info["duration"] * TARGET_RATE) * 2

        rows.append({
            "voice": pack, "cue": cue, "src": master.name,
            "seconds": info["duration"], "rate": info["rate"],
            "peak_db": level, "gain_db": gain, "bytes": size,
        })

    rows.sort(key=lambda r: (r["voice"], r["cue"]))
    print(f"{'voice':15} {'cue':12} {'secs':>5} {'peak':>7} {'gain':>6} {'KB':>6}  source")
    for r in rows:
        warn = "  ** longer than the asset cap: will be cut" if r["seconds"] > MAX_SECONDS else ""
        print(f"{r['voice']:15} {r['cue']:12} {r['seconds']:5.2f} {r['peak_db']:6.1f} "
              f"{r['gain_db']:+6.1f} {r['bytes'] / 1024:6.0f}  {r['src']}{warn}")

    total = sum(r["bytes"] for r in rows)
    print(f"\n{len(rows)} cue(s), {total / 1024:.0f} KB total"
          + ("" if args.check else f", written under {out_root}"))
    if ignored:
        print("\nskipped by design (no matching cue):")
        for name in ignored:
            print(f"  {name}")
    if unknown:
        print("\nnot matched to a cue (fix CUE_FILES, IGNORED_STEMS or the filename):", file=sys.stderr)
        for name in unknown:
            print(f"  {name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
