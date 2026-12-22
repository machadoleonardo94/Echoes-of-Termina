#!/usr/bin/env python3
"""Build the Echoes firmware manifest from the PlatformIO outputs.

The portal's "Check for updates" button reads `latest.json`; it never asks the
board to talk to the internet. This script is the release-side half: it reads the
same `-DECHOES_*` build flags the firmware compiled with, hashes each app image,
and writes an immutable version folder plus a `latest.json` pointer.

Usage
-----
    # after: pio run -e echoes-v1
    python tools/make_firmware_manifest.py --env echoes-v1

    # full release (every production target must have been built)
    python tools/make_firmware_manifest.py --notes "Console firmware card"

Output (default `releases/`):
    releases/latest.json
    releases/<version>/manifest.json
    releases/<version>/SHA256SUMS.txt
    releases/<version>/<board>/firmware.bin
    releases/<version>/<board>/firmware-full.bin   # N4, when present

The manifest is intentionally a plain build record, not provenance: there is no
signing key and no VCS tag. SHA-256 protects against a truncated/corrupted
download, not against a malicious publisher.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path

BOARD_NAMES = {
    "echoes-v1-n8": "Echoes V1 (N8)",
    "echoes-v1-n4": "Echoes V1 (N4)",
    "echoes-v1-n4-lite": "Echoes V1 (N4 LITE)",
    "echoes-v2": "Echoes V2",
}

SECTION_RE = re.compile(r"^\[([^\]]+)\]$")
KEY_RE = re.compile(r"^([A-Za-z0-9_.:-]+)\s*=\s*(.*)$")
DEFINE_RE = re.compile(r'-D([A-Za-z0-9_]+)=(?:"([^"]*)"|(\S+))')


@dataclass
class Target:
    env: str
    board: str
    name: str
    version: str
    build: int
    flash_mb: int
    psram: bool
    ota: bool
    sd_update: bool
    partition: str
    build_dir: Path


def parse_ini(path: Path) -> dict[str, dict[str, str]]:
    """Parse the small subset of INI PlatformIO uses, including continuation lines.

    A continuation is any indented line; `build_flags` is the one key that needs
    it. Comments are whole-line only (`;` or `#`), so URLs keep their characters.
    """
    sections: dict[str, dict[str, str]] = {}
    current: str | None = None
    last_key: str | None = None

    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.rstrip()
        stripped = line.strip()
        if not stripped or stripped.startswith(";") or stripped.startswith("#"):
            continue

        if line[0].isspace():
            if current is not None and last_key is not None:
                sections[current][last_key] += " " + stripped
            continue

        match = SECTION_RE.match(stripped)
        if match:
            current = match.group(1)
            sections.setdefault(current, {})
            last_key = None
            continue

        match = KEY_RE.match(stripped)
        if match and current is not None:
            key, value = match.group(1), match.group(2)
            sections[current][key] = value
            last_key = key
            continue

        last_key = None

    return sections


def resolve_flags(sections: dict[str, dict[str, str]], env: str, seen: set[str] | None = None) -> str:
    """Return the effective build_flags for an env, following `extends` and `${env.…}`."""
    seen = seen or set()
    if env in seen:
        raise SystemExit(f"platformio.ini: cyclic extends involving {env}")
    seen.add(env)

    section = sections.get(f"env:{env}", {})
    raw = section.get("build_flags", "")

    parent = section.get("extends", "").strip()
    if parent.startswith("env:"):
        parent_env = parent[4:]
        parent_flags = resolve_flags(sections, parent_env, seen)
        raw = raw.replace(f"${{env:{parent_env}.build_flags}}", parent_flags)

    shared = sections.get("env", {}).get("build_flags", "")
    raw = raw.replace("${env.build_flags}", shared)
    return raw


def parse_defines(flags: str) -> dict[str, str]:
    # platformio.ini writes quotes as \" inside the unquoted flag value.
    normalized = flags.replace('\\"', '"')
    defines: dict[str, str] = {}
    for match in DEFINE_RE.finditer(normalized):
        value = match.group(2) if match.group(2) is not None else match.group(3)
        defines[match.group(1)] = value
    return defines


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def as_bool(value: str | None) -> bool:
    return value not in (None, "", "0", "false", "False")


def collect_targets(sections: dict[str, dict[str, str]], root: Path, env_filter: list[str]) -> list[Target]:
    targets: list[Target] = []
    for section_name in sections:
        if not section_name.startswith("env:"):
            continue
        env = section_name[4:]
        if env_filter and env not in env_filter:
            continue
        if env.endswith("-bench"):
            # Diagnostic twin. It reports the same board ID as its production
            # env, so a manifest must never contain it as a separate image.
            continue

        flags = resolve_flags(sections, env)
        defines = parse_defines(flags)
        board = defines.get("ECHOES_BOARD_ID", "").strip()
        if not board:
            continue

        missing = [key for key in ("ECHOES_FW_VERSION", "ECHOES_BUILD_ID", "ECHOES_FLASH_MB",
                                   "ECHOES_PARTITION_LAYOUT") if not defines.get(key)]
        if missing:
            raise SystemExit(f"{env}: missing build flag(s): {', '.join(missing)}")

        try:
            build = int(defines["ECHOES_BUILD_ID"])
            flash_mb = int(defines["ECHOES_FLASH_MB"])
        except ValueError as exc:
            raise SystemExit(f"{env}: build/flash must be integers ({exc})") from exc

        targets.append(
            Target(
                env=env,
                board=board,
                name=BOARD_NAMES.get(board, board),
                version=defines["ECHOES_FW_VERSION"],
                build=build,
                flash_mb=flash_mb,
                psram=as_bool(defines.get("ECHOES_HAS_PSRAM")),
                ota=not as_bool(defines.get("ECHOES_NO_OTA")),
                sd_update=as_bool(defines.get("ECHOES_SD_RECOVERY")),
                partition=defines["ECHOES_PARTITION_LAYOUT"],
                build_dir=root / ".pio" / "build" / env,
            )
        )
    return targets


def find_merged_image(root: Path, target: Target) -> Path | None:
    """Return a merged (bootloader + partition + app) image for a UART-only board.

    A merged image must start with the ESP32 image magic at offset 0; an app-only
    file (or an empty placeholder) is not usable at 0x0 and is ignored.
    """
    candidates = [
        target.build_dir / "firmware-full.bin",
        root / "firmware-4mb-n4-full.bin",
        root / "firmware-full.bin",
    ]
    for candidate in candidates:
        if not candidate.is_file():
            continue
        with candidate.open("rb") as handle:
            magic = handle.read(1)
        if magic != b"\xE9":
            print(f"warning: {candidate.name} is not an ESP32 image (starts {magic.hex() or 'empty'}); ignored",
                  file=sys.stderr)
            continue
        return candidate
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent,
                        help="project root (default: the parent of tools/)")
    parser.add_argument("--out", type=Path, default=None,
                        help="output directory (default: <root>/releases)")
    parser.add_argument("--env", action="append", default=[], dest="envs",
                        help="only this PlatformIO env (repeatable or comma-separated)")
    parser.add_argument("--notes", default="", help="free-text release notes")
    parser.add_argument("--source", default="local build, no VCS",
                        help="free-text build source recorded in the manifest")
    parser.add_argument("--skip-missing", action="store_true",
                        help="warn instead of failing when an env has no firmware.bin")
    args = parser.parse_args()

    root = args.root.resolve()
    out_root = (args.out or (root / "releases")).resolve()
    env_filter = [item.strip() for group in args.envs for item in group.split(",") if item.strip()]
    sections = parse_ini(root / "platformio.ini")
    targets = collect_targets(sections, root, env_filter)

    if not targets:
        raise SystemExit("No release targets found (check --env and platformio.ini)")
    if env_filter:
        unknown = sorted(set(env_filter) - {target.env for target in targets})
        if unknown:
            raise SystemExit(f"Unknown or non-release env(s): {', '.join(unknown)}")

    images: list[dict] = []
    sums: list[tuple[str, str]] = []
    missing: list[str] = []
    build_ids = {target.build for target in targets}
    versions = {target.version for target in targets}
    if len(build_ids) > 1:
        raise SystemExit(f"Targets report different build IDs: {sorted(build_ids)}")
    if len(versions) > 1:
        raise SystemExit(f"Targets report different versions: {sorted(versions)}")

    version = targets[0].version
    build = targets[0].build
    version_dir = out_root / version

    for target in targets:
        app = target.build_dir / "firmware.bin"
        if not app.is_file():
            missing.append(f"{target.env} ({app})")
            continue

        board_dir = version_dir / target.board
        board_dir.mkdir(parents=True, exist_ok=True)
        app_out = board_dir / "firmware.bin"
        shutil.copy2(app, app_out)

        app_size = app_out.stat().st_size
        app_sha = sha256_file(app_out)
        image = {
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
            "file": f"{version}/{target.board}/firmware.bin",
            "size": app_size,
            "sha256": app_sha,
            "install": ["stage"] if (target.ota or target.sd_update) else ["uart"],
        }
        sums.append((app_sha, f"{target.board}/firmware.bin"))

        if not target.ota and not target.sd_update:
            merged = find_merged_image(root, target)
            if merged is None:
                print(f"warning: {target.env}: UART-only board has no merged image", file=sys.stderr)
            else:
                merged_out = board_dir / "firmware-full.bin"
                shutil.copy2(merged, merged_out)
                merged_size = merged_out.stat().st_size
                if merged_size <= app_size:
                    merged_out.unlink()
                    print(f"warning: {target.env}: merged image is not larger than the app; ignored",
                          file=sys.stderr)
                else:
                    merged_sha = sha256_file(merged_out)
                    image["merged"] = {
                        "file": f"{version}/{target.board}/firmware-full.bin",
                        "size": merged_size,
                        "sha256": merged_sha,
                        "offset": 0,
                    }
                    sums.append((merged_sha, f"{target.board}/firmware-full.bin"))

        images.append(image)
        print(f"{target.env:20s} {target.board:18s} {app_size:>9,d} B  {app_sha[:12]}...")

    if missing:
        message = "Missing firmware.bin for:\n  " + "\n  ".join(missing)
        if not args.skip_missing:
            raise SystemExit(message + "\nBuild them, or pass --skip-missing for a partial manifest.")
        print("warning: " + message, file=sys.stderr)

    if not images:
        raise SystemExit("No images were produced")

    images.sort(key=lambda image: image["board"])
    manifest = {
        "schema": 1,
        "product": "echoes-of-termina",
        "version": version,
        "build": build,
        "generated": datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z"),
        "source": args.source,
        "notes": args.notes,
        "images": images,
    }

    version_dir.mkdir(parents=True, exist_ok=True)
    manifest_text = json.dumps(manifest, indent=2) + "\n"
    (version_dir / "manifest.json").write_text(manifest_text, encoding="utf-8")
    (out_root / "latest.json").write_text(manifest_text, encoding="utf-8")

    sums.sort(key=lambda item: item[1])
    (version_dir / "SHA256SUMS.txt").write_text(
        "".join(f"{digest}  {name}\n" for digest, name in sums), encoding="utf-8"
    )

    print()
    print(f"version {version}, build {build}, {len(images)} image(s)")
    print(f"manifest  {out_root / 'latest.json'}")
    print(f"checksums {version_dir / 'SHA256SUMS.txt'}")
    if args.notes:
        print(f"notes     {args.notes}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
