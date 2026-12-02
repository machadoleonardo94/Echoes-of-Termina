"""Turn /Echoes/logs/stress_test.txt into the table rows used by the results doc.

The firmware writes one block per run (see docs/power-characterisation-v1-plan.md):

    [2026-11-27T14:03:11]
    mode=lights supply=battery fw=0.9.0-pre build=21 leds=28 tone=0
    v_off=4188 v_min=4021 sag=167 steps=51 last=255
    result=MAX reset=POWERON end=NORMAL
      b=5   v=4180 i=360
      ...

`r_fit` is the least-squares slope of V_REG against the model current over the ramp.
There is no pre-probe: a fixed load before the ramp can only brown the board out
early, and the ramp's own points give the better resistance. It uses the model
current, so it is not a measured resistance, and it stops at the V_REG sense point —
the load-side trace is not in it.

Usage:
    python Tools/Bench/stress_report.py /path/to/stress_test.txt
    python Tools/Bench/stress_report.py /path/to/stress_test.txt --out runs.csv
    python Tools/Bench/stress_report.py --self-test
"""

import argparse
import csv
import io
import sys


COLUMNS = [
    "when", "mode", "supply", "leds", "tone", "v_off", "v_min", "sag",
    "r_fit", "steps", "last", "result", "reset", "end",
]


def parse_blocks(text):
    """Split the report into dicts. A block starts at '[' and ends at a blank line."""
    blocks = []
    cur = None
    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            if cur is not None:
                blocks.append(cur)
            cur = {"when": line[1:-1], "_steps": []}
            continue
        if cur is None:
            continue
        if line.startswith("b=") or line.startswith("a="):
            step = {}
            for token in line.split():
                if "=" in token:
                    key, value = token.split("=", 1)
                    step[key] = value
            cur["_steps"].append(step)
            continue
        for token in line.split():
            if "=" in token:
                key, value = token.split("=", 1)
                cur[key] = value
    if cur is not None:
        blocks.append(cur)
    return blocks


def r_fit_mohm(steps):
    """Least squares through the ramp points; mV vs mA gives ohms directly."""
    pts = []
    for step in steps:
        try:
            i = float(step.get("i", 0))
            v = float(step.get("v", 0))
        except ValueError:
            continue
        if i > 0 and v > 0:
            pts.append((i, v))
    if len(pts) < 3:
        return None
    n = len(pts)
    sx = sum(p[0] for p in pts)
    sy = sum(p[1] for p in pts)
    sxx = sum(p[0] * p[0] for p in pts)
    sxy = sum(p[0] * p[1] for p in pts)
    den = n * sxx - sx * sx
    if abs(den) < 1e-9:
        return None
    slope = (n * sxy - sx * sy) / den  # mV/mA = ohm
    return max(0.0, -slope * 1000.0)


def rows(blocks):
    for block in blocks:
        fit = r_fit_mohm(block.get("_steps", []))
        yield {
            "when": block.get("when", ""),
            "mode": block.get("mode", ""),
            "supply": block.get("supply", ""),
            "leds": block.get("leds", ""),
            "tone": block.get("tone", ""),
            "v_off": block.get("v_off", ""),
            "v_min": block.get("v_min", ""),
            "sag": block.get("sag", ""),
            "r_fit": "" if fit is None else "%.0f" % fit,
            "steps": block.get("steps", ""),
            "last": block.get("last", ""),
            "result": block.get("result", ""),
            "reset": block.get("reset", ""),
            "end": block.get("end", ""),
        }


SELF_TEST = """\
[2026-11-27T14:03:11]
mode=lights supply=battery fw=0.9.0-pre build=21 leds=28 tone=0
v_off=4188 v_min=4021 sag=167 steps=51 last=255
result=MAX reset=POWERON end=NORMAL
  b=5 v=4180 i=360
  b=10 v=4172 i=720
  b=15 v=4164 i=1080
  b=20 v=4156 i=1440
  b=25 v=4148 i=1800

[2026-11-27T14:05:02]
mode=audio supply=battery fw=0.9.0-pre build=21 leds=28 tone=1000
v_off=4180 v_min=3501 sag=679 steps=21 last=85
result=FLOOR reset=BROWNOUT end=BOD
  a=5 v=4170 i=0
  a=10 v=4160 i=0
"""


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("report", nargs="?", help="path to stress_test.txt")
    parser.add_argument("--out", help="write the CSV here instead of stdout")
    parser.add_argument("--self-test", action="store_true", help="run the built-in fixture")
    args = parser.parse_args(argv)

    if args.self_test:
        text = SELF_TEST
    elif args.report:
        with open(args.report, "r", encoding="utf-8", errors="replace") as handle:
            text = handle.read()
    else:
        parser.error("give a report path or --self-test")

    blocks = parse_blocks(text)
    out = io.StringIO()
    writer = csv.DictWriter(out, fieldnames=COLUMNS)
    writer.writeheader()
    count = 0
    for row in rows(blocks):
        writer.writerow(row)
        count += 1

    csv_text = out.getvalue()
    if args.out:
        with open(args.out, "w", encoding="utf-8", newline="") as handle:
            handle.write(csv_text)
        print("wrote %d run(s) to %s" % (count, args.out))
    else:
        sys.stdout.write(csv_text)

    if args.self_test:
        got = [r for r in csv.DictReader(io.StringIO(csv_text))]
        assert len(got) == 2, got
        # The fixture drops 8 mV per 360 mA: 8/360 ohm = 22 mOhm.
        assert got[0]["r_fit"] == "22", got[0]
        assert got[1]["r_fit"] == "", got[1]
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
