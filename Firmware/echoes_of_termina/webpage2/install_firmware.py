"""Install the webpage2 drafts into the firmware.

What it does:
  * on the first run, copies the current PORTAL_HTML and CONTROL_HTML literals
    out of src/services/wifi_portal.h into src/services/webpage_old.h
  * replaces those two literals with webpage2/portal.html and control.html,
    minus the preview-only mock line
  * leaves every other line of wifi_portal.h alone

Safe to re-run after a copy change: the archive is written once and then left
alone, so a later install updates the pages without overwriting the legacy copy.

Run:   python webpage2/install_firmware.py
Then:  python tools/build_web.py
"""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "src" / "services" / "wifi_portal.h"
LEGACY = ROOT / "src" / "services" / "webpage_old.h"
DRAFTS = ROOT / "webpage2"

PAGES = (
    ("PORTAL_HTML", "portal.html"),
    ("CONTROL_HTML", "control.html"),
)

PREVIEW = re.compile(
    r"<!-- PREVIEW ONLY:.*?-->\n<script src=\"mock\.js\"></script>\n", re.S
)

LEGACY_HEADER = (
    "// Legacy console pages, kept while webpage2 is tested on the board.\n"
    "//\n"
    "// Exactly the two literals that wifi_portal.h served before the copy\n"
    "// rewrite. Nothing includes this file: it is a snapshot, not a build input.\n"
    "// To go back, copy a literal back over its counterpart in wifi_portal.h and\n"
    "// rerun python tools/build_web.py.\n"
    "#pragma once\n\n"
)


def extract(source: str, name: str) -> str:
    match = re.search(
        r'static const char ' + name + r'\[\] = R"rawliteral\((.*?)\)rawliteral";',
        source,
        re.S,
    )
    if match is None:
        raise SystemExit(f"[install] could not find {name} in {HEADER}")
    return match.group(1)


def main() -> int:
    header = HEADER.read_text(encoding="utf-8")
    before = len(header)

    drafts = {}
    for name, filename in PAGES:
        draft = (DRAFTS / filename).read_text(encoding="utf-8")
        draft, stripped = PREVIEW.subn("", draft)
        if stripped != 1:
            raise SystemExit(
                f"[install] {filename}: expected one preview block, found {stripped}"
            )
        if not draft.startswith("\n<!DOCTYPE html>") or "</body></html>" not in draft[-40:]:
            raise SystemExit(f"[install] {filename}: unexpected page shape")
        drafts[name] = draft

    if all(extract(header, name) == drafts[name] for name in drafts):
        print("[install] already installed (header matches the drafts)")
        return 0

    if not LEGACY.exists():
        legacy_portal = extract(header, "PORTAL_HTML")
        if "Stream URL" not in legacy_portal:
            raise SystemExit(
                "[install] webpage_old.h is missing and PORTAL_HTML does not look "
                "like the legacy page; restore the archive before updating"
            )
        legacy = LEGACY_HEADER
        for name, _ in PAGES:
            body = extract(header, name)
            legacy += (
                "static const char WEBPAGE_OLD_"
                + name
                + '[] = R"rawliteral('
                + body
                + ')rawliteral";\n\n'
            )
        LEGACY.write_text(legacy, encoding="utf-8", newline="\n")
        print(f"[install] webpage_old.h: {len(legacy)} chars (archived)")
    else:
        print("[install] webpage_old.h exists; leaving the archive alone")

    for name, filename in PAGES:
        pattern = (
            r'(static const char ' + name + r'\[\] = R"rawliteral\()(.*?)(\)rawliteral";)'
        )
        header, count = re.subn(
            pattern,
            lambda m: m.group(1) + drafts[name] + m.group(3),
            header,
            count=1,
            flags=re.S,
        )
        if count != 1:
            raise SystemExit(f"[install] {name}: literal not replaced")

    HEADER.write_text(header, encoding="utf-8", newline="\n")
    print(f"[install] wifi_portal.h: {before} -> {len(header)} chars")
    print("[install] next: python tools/build_web.py")
    return 0


main()
