#!/usr/bin/env python3
"""
audio_to_mp3.py - Convert .opus / .ogg / .m4a audio files to .mp3 using ffmpeg.

Drag one or more .opus, .ogg or .m4a files onto `audio_to_mp3.bat` (or this script).
The resulting .mp3 files are written next to this script, ready to be uploaded
to the SD card over the web UI.

Requirements:
  - Python 3
  - ffmpeg on your PATH  (https://ffmpeg.org/download.html)
    ffprobe is used for the progress bar; without it the bar still runs, but
    shows elapsed time instead of a percentage.

Why .mp3: the ESP32-audioI2S decoder has no OPUS/OGG-Vorbis decoder, so .opus
and .ogg files must be transcoded first; .m4a is converted too so the card carries
one predictable format. MP3 keeps file sizes small for the SD card.

The bar is written to the console with a carriage return, so it works in the
window the .bat opens. When the output is piped or redirected (a log file, CI),
it degrades to one line per 10 % instead of thousands of rewrites.
"""

import os
import subprocess
import sys

# The directory containing this script: where the .mp3 files are written.
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))

# Inputs this tool transcodes to MP3.
SOURCE_EXTS = {".opus", ".ogg", ".m4a"}

# MP3 bitrate (kbps). 128k is a good size/quality balance when re-encoding an
# already-lossy source (Opus, M4A); higher just grows the file without recovering
# quality.
MP3_BITRATE = "128k"

BAR_WIDTH = 28


def _fmt_time(seconds):
    """1:05 style duration."""
    total = max(0, int(seconds))
    return f"{total // 60}:{total % 60:02d}"


def _probe_duration(path):
    """Length of *path* in seconds, or 0.0 when ffprobe cannot say."""
    try:
        result = subprocess.run(
            ["ffprobe", "-v", "error",
             "-show_entries", "format=duration",
             "-of", "default=noprint_wrappers=1:nokey=1", path],
            capture_output=True, text=True, timeout=30,
        )
    except (OSError, subprocess.SubprocessError):
        return 0.0
    try:
        return float(result.stdout.strip())
    except ValueError:
        return 0.0


def _draw(done, total, out_bytes, pad_to):
    """One progress line, rewritten in place. Returns the new pad width."""
    if total > 0:
        fraction = min(1.0, done / total)
        filled = int(round(fraction * BAR_WIDTH))
        bar = "#" * filled + "-" * (BAR_WIDTH - filled)
        line = (f"  [{bar}] {fraction * 100:3.0f}%  "
                f"{_fmt_time(done)}/{_fmt_time(total)}  "
                f"{out_bytes / 1048576:5.1f} MB")
    else:
        line = f"  {_fmt_time(done)} elapsed  {out_bytes / 1048576:5.1f} MB"
    # Pad so a shorter line cannot leave the tail of a longer one behind.
    line = line.ljust(pad_to)
    sys.stdout.write("\r" + line)
    sys.stdout.flush()
    return len(line)


def _stream_progress(proc, total):
    """
    Read ffmpeg's -progress stream until it ends.

    Returns (returncode, output_bytes, complaints). Anything that is not a
    key=value line is kept in *complaints*: with -loglevel error those are the
    failure messages, and they are only printed if the conversion fails.
    """
    tty = sys.stdout.isatty()
    out_bytes = 0
    pad_to = 0
    bucket = -1
    last_done = -1.0
    complaints = []

    for raw in proc.stdout:
        key, _, value = raw.strip().partition("=")
        if key == "total_size" and value.isdigit():
            out_bytes = int(value)
        elif key in ("out_time_us", "out_time_ms") and value.lstrip("-").isdigit():
            # out_time_ms is microseconds in ffmpeg despite the name; both keys
            # are divided the same way. ffmpeg prints both in the same progress
            # block, so an unchanged value is the second copy, not new work.
            done = max(0.0, int(value) / 1_000_000)
            if abs(done - last_done) < 0.001:
                continue
            last_done = done
            if tty:
                pad_to = _draw(done, total, out_bytes, pad_to)
            else:
                percent = int(100 * done / total) if total > 0 else 0
                if percent // 10 != bucket:
                    bucket = min(percent, 100) // 10
                    print(f"  {min(percent, 100):3d}%  {_fmt_time(done)}")
        elif key == "progress" and value.strip() == "end":
            # The last out_time_us often already lands on 100%; do not redraw it.
            if tty and (total <= 0 or last_done < total * 0.999):
                pad_to = _draw(total if total > 0 else 0, total, out_bytes, pad_to)
        elif "=" not in raw and raw.strip():
            complaints.append(raw.rstrip())

    code = proc.wait()
    if tty and pad_to:
        sys.stdout.write("\n")
        sys.stdout.flush()
    return code, out_bytes, complaints


def convert(path):
    """Transcode one file. Returns True on success."""
    path = os.path.abspath(path)
    if not os.path.isfile(path):
        print(f"[skip] not a file: {path}")
        return False

    if os.path.splitext(path)[1].lower() not in SOURCE_EXTS:
        print(f"[skip] not an .opus/.ogg/.m4a file: {os.path.basename(path)}")
        return False

    name = os.path.basename(path)
    stem = os.path.splitext(name)[0]
    out = os.path.join(SCRIPT_DIR, stem + ".mp3")

    if os.path.abspath(out).lower() == path.lower():
        print(f"[skip] would overwrite the source: {name}")
        return False

    total = _probe_duration(path)
    print(f"Converting {name}")
    length = f"  ({_fmt_time(total)} source)" if total > 0 else ""
    print(f"  -> {os.path.basename(out)}  {MP3_BITRATE}{length}")

    cmd = [
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-nostats",
        "-progress", "pipe:1", "-y",
        "-i", path,
        "-codec:a", "libmp3lame", "-b:a", MP3_BITRATE,
        out,
    ]

    try:
        proc = subprocess.Popen(
            cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, bufsize=1,
        )
    except FileNotFoundError:
        print("  ERROR: ffmpeg not found. Install it and make sure it is on your PATH.")
        return False
    except OSError as exc:
        print(f"  ERROR: {exc}")
        return False

    try:
        code, out_bytes, complaints = _stream_progress(proc, total)
    except KeyboardInterrupt:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
        print("\n  cancelled")
        return False

    if code != 0:
        for line in complaints[-6:]:  # the tail is where ffmpeg explains itself
            print(f"  {line}")
        print(f"  FAILED (ffmpeg exit {code})")
        return False

    size = out_bytes or (os.path.getsize(out) if os.path.exists(out) else 0)
    print(f"  OK -> {out} ({size / 1048576:.1f} MB)")
    return True


def main():
    if len(sys.argv) < 2:
        print("Drag one or more .opus/.ogg/.m4a files onto audio_to_mp3.bat to convert them.")
        print(f"The .mp3 files are written next to this script: {SCRIPT_DIR}")
        _pause_if_interactive()
        return

    done = 0
    for arg in sys.argv[1:]:
        if convert(arg):
            done += 1

    skipped = len(sys.argv) - 1 - done
    print()
    print(f"Done: {done} converted" + (f", {skipped} skipped or failed" if skipped else ""))
    print(f"Output folder: {SCRIPT_DIR}")
    _pause_if_interactive()


def _pause_if_interactive():
    """Keep the drag-and-drop console window open. Piped runs are unaffected."""
    if not sys.stdin.isatty():
        return
    try:
        input("Press Enter to close...")
    except (EOFError, OSError, KeyboardInterrupt):
        pass


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
