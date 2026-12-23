#!/usr/bin/env python3
"""Build Docs/README.md from the status line at the top of every document, and check it.

Each hand-maintained document opens with one line:

    > **Status:** current · verified 2026-12-09 · owner firmware

    status    current | draft | historical | superseded
    verified  the date a person last checked the document against what it describes
    owner     hardware | firmware | desktop | tools | media | docs

Usage:
    python Tools/docs/index.py           # rebuild Docs/README.md
    python Tools/docs/index.py --check   # exit 1 if the index is stale, a document has no
                                         # valid status line, or a relative link dangles

Generated files and vendored libraries are skipped: a script rebuilds them, and a
hand-added status line would be overwritten on the next run.
"""
from __future__ import annotations

import datetime as dt
import re
import sys
from pathlib import Path
from urllib.parse import unquote

REPO = Path(__file__).resolve().parents[2]
OUT = REPO / "Docs" / "README.md"

STATUSES = ("current", "draft", "historical", "superseded")
OWNERS = ("hardware", "firmware", "desktop", "mobile", "tools", "media", "docs")
ROOT_ORDER = ("Hardware", "Firmware", "Software", "Media", "Tools", "Docs")
STATUS_RANK = {name: rank for rank, name in enumerate(STATUSES)}

STATUS_RE = re.compile(
    r"^> \*\*Status:\*\* (current|draft|historical|superseded)"
    r" · verified (\d{4}-\d{2}-\d{2}) · owner ([a-z]+)\s*$"
)
STATUS_START_RE = re.compile(r"^> \*\*Status")
H1_RE = re.compile(r"^# (.+)$")
LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
FENCE_RE = re.compile(r"^```")

SKIP_DIRS = {
    ".git", ".pio", ".esphome", "node_modules", "__pycache__", "build", "dist",
    "lib", ".venv", "venv", ".tmp", ".render-libs", ".wheels",
    ".uv-cache", ".uv-python", ".uv-tools",
}
SKIP_FILES = {"Hardware/Simulation/marajoara_v3_power/results/summary.md"}
HEAD_LINES = 40
STALE_DAYS = 90


def documents():
    """Every hand-maintained markdown file, with its title, status tuple and lines."""
    found = []
    for path in sorted(REPO.rglob("*.md")):
        rel = path.relative_to(REPO)
        if rel == OUT.relative_to(REPO) or rel.as_posix() in SKIP_FILES:
            continue
        if SKIP_DIRS.intersection(rel.parts[:-1]):
            continue
        lines = path.read_text(encoding="utf-8").splitlines()
        title = rel.name
        status = None
        for line in lines[:HEAD_LINES]:
            heading = H1_RE.match(line)
            if heading and title == rel.name:
                title = heading.group(1).strip()
            match = STATUS_RE.match(line)
            if match and status is None:
                status = match.groups()
        found.append((rel, title, status, lines))
    return found


def link_target(raw):
    raw = raw.strip()
    if raw.startswith("<") and ">" in raw:
        return raw[1:raw.index(">")]
    return raw.split()[0] if raw.split() else ""


def broken_links(rel, lines):
    in_fence = False
    for line in lines:
        if FENCE_RE.match(line):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for match in LINK_RE.finditer(line):
            target = link_target(match.group(1))
            if not target or "://" in target or target.startswith(("#", "mailto:")):
                continue
            target = target.split("#")[0]
            target = re.sub(r":\d+(?:-\d+)?$", "", target)  # file.h:172 points at a source line
            if target and not (REPO / rel.parent / unquote(target)).exists():
                yield target


def problems(found):
    issues = []
    for rel, _title, status, lines in found:
        if status is None:
            near = next((l for l in lines[:HEAD_LINES] if STATUS_START_RE.match(l)), None)
            detail = f"malformed status line: {near.strip()}" if near else "no status line"
            issues.append(f"{rel.as_posix()}: {detail}")
            continue
        _state, verified, owner = status
        if owner not in OWNERS:
            issues.append(f"{rel.as_posix()}: unknown owner {owner!r} (use {', '.join(OWNERS)})")
        try:
            dt.date.fromisoformat(verified)
        except ValueError:
            issues.append(f"{rel.as_posix()}: verified is not a date: {verified}")
        issues.extend(f"{rel.as_posix()}: broken link {target}" for target in broken_links(rel, lines))
    return issues


def root_key(root):
    if root == "(root)":
        return (-1, "")
    if root in ROOT_ORDER:
        return (ROOT_ORDER.index(root), root)
    return (len(ROOT_ORDER), root.lower())


def render(found):
    groups = {}
    for rel, title, status, _lines in found:
        parts = rel.parts
        root = parts[0] if len(parts) > 1 else "(root)"
        folder = "/".join(parts[1:-1])
        groups.setdefault(root, {}).setdefault(folder, []).append((rel, title, status))

    counts = []
    for name in STATUSES:
        number = sum(1 for item in found if item[2] and item[2][0] == name)
        if number:
            counts.append(f"{number} {name}")

    out = [
        "# Documentation index",
        "",
        "<!-- Generated by Tools/docs/index.py from the Status line at the top of every",
        "     document. Rebuild with `python Tools/docs/index.py`; do not edit by hand. -->",
        "",
        f"{len(found)} documents: {', '.join(counts)}.",
        "",
        "Every document starts with",
        "",
        "> **Status:** current · verified 2026-12-09 · owner firmware",
        "",
        "`current` is true as of its verified date and is the only status the README or the",
        "code should link to. `draft` is still in progress. `historical` was a correct",
        "snapshot of its date, not of today. `superseded` names its replacement. `verified`",
        "is the date a person last checked the document against what it describes.",
        "",
    ]

    for root in sorted(groups, key=root_key):
        out.append(f"## {'Root' if root == '(root)' else root}")
        out.append("")
        for folder in sorted(groups[root], key=lambda f: (f != "", f)):
            if folder:
                out.append(f"### {folder}")
                out.append("")
            out.append("| Document | Status | Verified |")
            out.append("|---|---|---|")
            entries = sorted(
                groups[root][folder],
                key=lambda e: (STATUS_RANK[e[2][0]] if e[2] else 9, e[0].as_posix().lower()),
            )
            for rel, title, status in entries:
                link = "../" + rel.as_posix().replace(" ", "%20")
                state = status[0] if status else "missing"
                verified = status[1] if status else "—"
                out.append(f"| [{title.replace('|', chr(92) + '|')}]({link}) | {state} | {verified} |")
            out.append("")
    return "\n".join(out).rstrip() + "\n"


def main(argv):
    check_only = "--check" in argv[1:]
    found = documents()

    if not check_only:
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(render(found), encoding="utf-8", newline="\n")
        print(f"wrote {OUT.relative_to(REPO).as_posix()}: {len(found)} documents")
        return 0

    issues = problems(found)
    try:
        on_disk = OUT.read_text(encoding="utf-8")
    except FileNotFoundError:
        on_disk = None
    if on_disk != render(found):
        issues.append("Docs/README.md is stale; run: python Tools/docs/index.py")

    today = dt.date.today()
    for rel, _title, status, _lines in found:
        if not status or status[0] != "current":
            continue
        try:
            age = (today - dt.date.fromisoformat(status[1])).days
        except ValueError:
            continue
        if age > STALE_DAYS:
            print(f"warning: {rel.as_posix()} is current but verified {age} days ago", file=sys.stderr)

    for issue in issues:
        print(issue, file=sys.stderr)
    if issues:
        print(f"{len(issues)} problem(s)", file=sys.stderr)
        return 1
    print(f"Docs/README.md is up to date: {len(found)} documents")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
