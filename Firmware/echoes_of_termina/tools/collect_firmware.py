#!/usr/bin/env python3
"""Build and collect firmware images into a flat, build-numbered release folder.

This is the release-side companion to the console's "Check for updates" button.
It builds the selected PlatformIO environments (unless `--no-build`), reads the
same `-DECHOES_*` flags the firmware compiled with, copies each app image into a
flat folder, and gives it a name a human can identify without opening the
manifest:

    releases/Echoes_V1_N8_B20.bin
    releases/Echoes_V1_N4_B20.bin
    releases/Echoes_V2_N8R2_B20.bin
    releases/latest.json
    releases/SHA256SUMS.txt

The build number is part of the filename, so old builds stay distinct; the
script never deletes previous images. `latest.json` points at the current files
and is the only mutable document.

Typical run, then upload the whole folder to the R2 prefix:

    python tools/collect_firmware.py

    # upload releases/ to:
    # https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/
    # upload latest.json last

If `.pio/build` already contains the images and you do not want an incremental
rebuild, use `--no-build`:

    python tools/collect_firmware.py --no-build

The default `file` URLs in latest.json are absolute, using `--base-url`. If the
manifest is served from a different prefix, pass `--base-url`, or pass an empty
`--base-url` to write filenames relative to latest.json.

The app-image check rejects a merged factory image: those belong at 0x0 over
UART, not in an OTA slot.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

# Import the platformio.ini/flags parser from the manifest generator. It has a
# __main__ guard, so this import has no side effects.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_firmware_manifest import Target, collect_targets, parse_ini, sha256_file

DEFAULT_BASE_URL = "https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/"

# Human names used in the filename. The board ID remains the manifest's stable
# contract; this map only makes the R2 object listing readable.
FILE_STEMS = {
    "echoes-v1-n8": "Echoes_V1_N8",
    "echoes-v1-n4": "Echoes_V1_N4",
    "echoes-v1-n4-lite": "Echoes_V1_N4_LITE",
    "echoes-v2": "Echoes_V2_N8R2",
}


def file_stem(target: Target) -> str:
    stem = FILE_STEMS.get(target.board)
    if stem:
        return stem
    # A future board should get an explicit entry above. Fall back to a stable,
    # filesystem-safe name rather than failing the whole release.
    stem = re.sub(r"[^A-Za-z0-9]+", "_", target.name).strip("_")
    return stem or target.board


def normalize_base_url(value: str) -> str:
    value = (value or "").strip()
    if value and not value.endswith("/"):
        value += "/"
    return value


def default_out(root: Path) -> Path:
    # The project's release folder is releases/ (it was firmware/ earlier).
    # Keep accepting either so a fresh checkout and an old one behave alike.
    if (root / "releases").is_dir():
        return root / "releases"
    return root / "firmware"


def is_app_image(path: Path) -> bool:
    """True for an ESP32 app-only image (0xE9 + app descriptor at 0x20)."""
    try:
        with path.open("rb") as handle:
            header = handle.read(0x24)
    except OSError:
        return False
    return (
        len(header) == 0x24
        and header[0] == 0xE9
        and header[0x20:0x24] == b"\x32\x54\xCD\xAB"
    )


def pio_executable() -> str:
    for name in ("pio", "platformio"):
        executable = shutil.which(name)
        if executable:
            return executable
    raise SystemExit("PlatformIO not found. Install it, or pass --no-build to export existing images.")


def build_targets(root: Path, targets: list[Target], dry_run: bool) -> None:
    print(
        "build: pio run " + " ".join(f"-e {target.env}" for target in targets),
        flush=True,
    )
    if dry_run:
        print("would run the build (dry-run: no compiler invocation)", flush=True)
        return

    command = [pio_executable(), "run"]
    for target in targets:
        command.extend(["-e", target.env])

    result = subprocess.run(command, cwd=str(root))
    if result.returncode != 0:
        raise SystemExit(f"PlatformIO build failed (exit {result.returncode}); nothing was exported")


def main() -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="project root (default: the parent of tools/)",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="output folder (default: <root>/releases if it exists, else <root>/firmware)",
    )
    parser.add_argument(
        "--env",
        action="append",
        default=[],
        dest="envs",
        help="only this PlatformIO env (repeatable or comma-separated)",
    )
    build_group = parser.add_mutually_exclusive_group()
    build_group.add_argument(
        "--build",
        dest="build",
        action="store_true",
        help="run pio run for the selected envs before collecting (default)",
    )
    build_group.add_argument(
        "--no-build",
        dest="build",
        action="store_false",
        help="use the existing .pio/build images without rebuilding",
    )
    parser.set_defaults(build=True)
    parser.add_argument(
        "--base-url",
        default=DEFAULT_BASE_URL,
        help="public prefix written into latest.json (default: the R2 Echoes/ prefix; "
        "pass an empty string for relative filenames)",
    )
    parser.add_argument("--notes", default="", help="free-text release notes")
    parser.add_argument(
        "--source",
        default="local build, no VCS",
        help="free-text build source recorded in the manifest",
    )
    parser.add_argument(
        "--production-only",
        action="store_true",
        help="omit boards with no field update path (today: the plain N4 dev target)",
    )
    parser.add_argument(
        "--skip-missing",
        action="store_true",
        help="warn instead of failing when an env has no firmware.bin",
    )
    parser.add_argument(
        "--no-manifest",
        action="store_true",
        help="copy and checksum only; do not rewrite latest.json",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="print what would be copied without writing anything",
    )
    args = parser.parse_args()

    root = args.root.resolve()
    out = args.out if args.out is not None else default_out(root)
    if not out.is_absolute():
        out = (root / out).resolve()
    else:
        out = out.resolve()

    base_url = normalize_base_url(args.base_url)
    if base_url and not re.match(r"^https?://", base_url, re.IGNORECASE):
        raise SystemExit("--base-url must start with http:// or https://, or be empty")

    env_filter = [
        item.strip() for group in args.envs for item in group.split(",") if item.strip()
    ]
    sections = parse_ini(root / "platformio.ini")
    all_targets = collect_targets(sections, root, env_filter)

    if not all_targets:
        raise SystemExit("No release targets found (check --env and platformio.ini)")
    if env_filter:
        unknown = sorted(set(env_filter) - {target.env for target in all_targets})
        if unknown:
            raise SystemExit(f"Unknown or non-release env(s): {', '.join(unknown)}")

    targets = all_targets
    if args.production_only:
        targets = [target for target in targets if target.ota or target.sd_update]
    if not targets:
        raise SystemExit("No OTA/SD-updatable production targets selected")

    builds = {target.build for target in targets}
    versions = {target.version for target in targets}
    if len(builds) > 1:
        raise SystemExit(f"Targets report different build IDs: {sorted(builds)}")
    if len(versions) > 1:
        raise SystemExit(f"Targets report different versions: {sorted(versions)}")

    if args.build:
        build_targets(root, targets, args.dry_run)

    missing = [
        target
        for target in targets
        if not (target.build_dir / "firmware.bin").is_file()
    ]
    if missing:
        lines = "\n  ".join(
            f"{target.env} ({target.build_dir / 'firmware.bin'})" for target in missing
        )
        message = "Missing firmware.bin for:\n  " + lines
        if not args.skip_missing:
            raise SystemExit(
                message
                + "\nRun without --no-build to let this script build them, "
                  "or build them with pio run, or pass --skip-missing for a partial release."
            )
        print("warning: " + message, file=sys.stderr)
        targets = [
            target
            for target in targets
            if (target.build_dir / "firmware.bin").is_file()
        ]

    if not targets:
        raise SystemExit("No built firmware images were found")

    # Build the manifest in the same order as the filename map, then by board.
    order = {board: index for index, board in enumerate(FILE_STEMS)}
    targets.sort(key=lambda target: (order.get(target.board, 99), target.board))

    seen_stems: dict[str, str] = {}
    for target in targets:
        stem = file_stem(target)
        if stem in seen_stems:
            raise SystemExit(
                f"Filename collision: {target.env} and {seen_stems[stem]} both use {stem}"
            )
        seen_stems[stem] = target.env

    if not args.dry_run:
        out.mkdir(parents=True, exist_ok=True)

    images: list[dict] = []
    checksums: list[tuple[str, str]] = []

    for target in targets:
        source = target.build_dir / "firmware.bin"
        stem = file_stem(target)
        filename = f"{stem}_B{target.build}.bin"
        destination = out / filename

        if not is_app_image(source):
            raise SystemExit(
                f"{source} is not an app-only ESP32 image. "
                "Merged/factory images belong at 0x0 over UART."
            )

        size = source.stat().st_size
        if size < 262144:
            raise SystemExit(
                f"{source} is only {size} bytes; that is not a plausible firmware image"
            )
        digest = sha256_file(source)

        action = "copy"
        if destination.exists():
            if sha256_file(destination) == digest:
                action = "keep"
            else:
                action = "replace"

        if not args.dry_run:
            if action != "keep":
                shutil.copy2(source, destination)
            if destination.stat().st_size != size:
                raise SystemExit(f"copy size mismatch for {destination}")
            if sha256_file(destination) != digest:
                raise SystemExit(f"copy hash mismatch for {destination}")

        file_url = f"{base_url}{filename}" if base_url else filename
        images.append(
            {
                "board": target.board,
                "name": target.name,
                "chip": "ESP32",
                "flash_mb": target.flash_mb,
                "psram": target.psram,
                "ota": target.ota,
                "sd_update": target.sd_update,
                "partition": target.partition,
                "version": target.version,
                "build": target.build,
                "file": file_url,
                "size": size,
                "sha256": digest,
                "install": ["stage"] if (target.ota or target.sd_update) else ["uart"],
            }
        )
        checksums.append((digest, filename))

        verb = "would " + action if args.dry_run else action
        print(
            f"{target.env:18s} {verb:9s} {filename:38s} "
            f"{size:>9,d} B  {digest[:12]}..."
        )

    version = targets[0].version
    build = targets[0].build

    if not args.dry_run and not args.no_manifest:
        manifest = {
            "schema": 1,
            "product": "echoes-of-termina",
            "version": version,
            "build": build,
            "generated": datetime.now(timezone.utc)
            .replace(microsecond=0)
            .isoformat()
            .replace("+00:00", "Z"),
            "source": args.source,
            "notes": args.notes,
            "images": images,
        }
        (out / "latest.json").write_text(
            json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
        )

    if not args.dry_run:
        (out / "SHA256SUMS.txt").write_text(
            "".join(f"{digest}  {name}\n" for digest, name in checksums),
            encoding="utf-8",
        )

    print()
    print(f"output: {out}")
    if not args.no_manifest:
        print(f"manifest: {out / 'latest.json'}")
    print(f"checksums: {out / 'SHA256SUMS.txt'}")
    if base_url:
        print(f"upload prefix: {base_url}")
        print(f"manifest URL: {base_url}latest.json")
        if "r2.dev" in base_url:
            print(
                "note: r2.dev is a development endpoint and is rate-limited; "
                "use an R2 custom domain before scaling.",
                file=sys.stderr,
            )
    else:
        print("manifest file paths are relative; serve latest.json next to the .bin files")
    print("Upload latest.json last so a half-uploaded release is never announced.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
