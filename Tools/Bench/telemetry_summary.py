"""Summarise a telemetry log file or folder.

Usage:
    python Tools/Bench/telemetry_summary.py <file-or-dir> [--quiet]

Reads the format documented in docs/telemetry.md and reports event counts, boot
records, time fixes and the battery series. It also validates the format: any
line that is not `HH:MM:SS,EVENT,key=value,...` is reported, which is how a
comma inside a value (or a half-written line) gets caught early.

Exit code 1 when malformed lines are found, so it can be used as a check.
"""
import os
import re
import sys
from collections import Counter

TIME_RE = re.compile(r"^(\d\d:\d\d:\d\d|--:--:--)$")
UP_RE = re.compile(r"^up=\d+$")


def files_in(path):
    if os.path.isfile(path):
        return [path]
    return sorted(
        os.path.join(path, n)
        for n in os.listdir(path)
        if n.endswith(".txt") and n != "0000-00-00.txt"
    )


def parse(path):
    rows = []
    bad = []
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for number, line in enumerate(f, 1):
            line = line.rstrip("\r\n")
            if not line:
                continue
            parts = line.split(",")
            if len(parts) < 3 or not TIME_RE.match(parts[0]):
                bad.append((number, line))
                continue
            fields = {}
            malformed = False
            for item in parts[2:]:
                if "=" in item:
                    k, v = item.split("=", 1)
                    fields[k] = v
                else:
                    malformed = True
            if malformed or not any(UP_RE.match(p) for p in parts[2:]):
                bad.append((number, line))
                continue
            rows.append({"time": parts[0], "event": parts[1], "f": fields, "file": path})
    return rows, bad


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) != 1:
        print(__doc__)
        return 2
    paths = files_in(args[0])
    if not paths:
        print("no .txt files found")
        return 2

    all_rows, all_bad = [], []
    for p in paths:
        rows, bad = parse(p)
        all_rows += rows
        all_bad += [(os.path.basename(p), n, l) for n, l in bad]
        print("%-24s %4d lines" % (os.path.basename(p), len(rows)))

    counts = Counter(r["event"] for r in all_rows)
    print("\nevents: " + ", ".join("%s=%d" % (k, counts[k]) for k in sorted(counts)))

    boots = [r for r in all_rows if r["event"] == "BOOT"]
    if boots:
        print("\nboots:")
        for r in boots:
            f = r["f"]
            print(
                "  %s build=%s reason=%-8s boot=%-4s downtime=%-6s src=%s synced=%s"
                % (
                    r["time"], f.get("build", "?"), f.get("reason", "?"),
                    f.get("boot", "?"), f.get("downtime", "?"),
                    f.get("src", "?"), f.get("synced", "?"),
                )
            )

    fixes = [r for r in all_rows if r["event"] == "TIME" and "boot_downtime" in r["f"]]
    if fixes:
        print("\ntime fixes (boot_downtime = real gap from the previous run):")
        for r in fixes:
            f = r["f"]
            print(
                "  %s jumped=%-6s boot_downtime=%-6s src=%s"
                % (r["time"], f.get("jumped", "0"), f.get("boot_downtime", "-"), f.get("src", "?"))
            )

    volts = [r for r in all_rows if r["event"] == "VOLT" and "mv" in r["f"]]
    if volts:
        mvs = [int(r["f"]["mv"]) for r in volts]
        print(
            "\nbattery: %d samples, %d..%d mV, first pct=%s last pct=%s"
            % (len(mvs), min(mvs), max(mvs),
               volts[0]["f"].get("pct", "?"), volts[-1]["f"].get("pct", "?"))
        )

    if all_bad:
        print("\nMALFORMED %d line(s):" % len(all_bad))
        for name, number, line in all_bad[:10]:
            print("  %s:%d  %s" % (name, number, line))
        return 1

    print("\nformat OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
