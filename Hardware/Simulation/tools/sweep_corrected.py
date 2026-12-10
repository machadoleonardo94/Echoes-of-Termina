"""Sweep the corrected deck over the five benchmark ambients (the 25 C point is
the one asked for; the rest show how fast it degrades).

Writes results/corrected_sweep.csv and prints the table.

Usage:
    python Hardware/Simulation/tools/sweep_corrected.py
"""
from __future__ import annotations

import csv
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from gen_corrected_case import (OUT, LTSPICE, deck, rs1_at, copper_at,  # noqa: E402
                                RS2, RS3, VBATT, I1, I2, case_tag)

TEMPS = (25, 40, 50, 70, 80)
CASES = OUT / "corrected"
KEYS = ("icell31", "vvcc31", "vload1_31", "vload2_31", "vusb31", "vgs34_31",
        "prs1", "pq1", "pq3", "pq4", "prs2", "prs3", "pbleed",
        "pcell31", "pout31", "vvcc56", "id1_56", "pout56")


def main() -> None:
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--vbatt", type=float, default=VBATT)
    ap.add_argument("--i1", type=float, default=I1)
    ap.add_argument("--i2", type=float, default=I2)
    ap.add_argument("--packs", type=int, default=1, choices=(1, 2))
    args = ap.parse_args()
    tag = case_tag(args.vbatt, args.i1, args.i2, args.packs)
    cases = OUT / ("corrected" if tag == "corrected"
                   else tag if tag.startswith("corrected_")
                   else f"corrected_{tag}")

    cases.mkdir(parents=True, exist_ok=True)
    rows = []
    for t in TEMPS:
        path = cases / f"S_{t}C.cir"
        txt = deck(t, args.vbatt, args.i1, args.i2, args.packs).replace(
            ".lib models\\", ".lib ..\\models\\")
        path.write_text(txt, encoding="cp1252")
        subprocess.run([str(LTSPICE), "-b", path.name], cwd=path.parent,
                       check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        log = path.with_suffix(".log").read_text(encoding="utf-8", errors="replace")
        m = {k: float(v) for k, v in
             re.findall(r"^(\w+):\s+.*=\s*([-+\d.eE]+)", log, re.M)}
        if not m:
            print(f"FAILED {t} C")
            continue
        row = {"temp": t}
        row.update({k: round(m.get(k, 0.0), 6) for k in KEYS})
        for extra in ("ip1_31", "ip2_31", "prs4"):
            if extra in m:
                row[extra] = round(m[extra], 6)
        row["eta31"] = round(100 * row["pout31"] / row["pcell31"], 2)
        row["tj_q4"] = round(t + 125 * row["pq4"], 1)
        rows.append(row)
        (path.with_suffix(".raw")).unlink(missing_ok=True)
        (path.with_suffix(".db")).unlink(missing_ok=True)

    csv_path = OUT / "results" / (f"sweep_{tag}.csv" if tag != "corrected"
                                  else "corrected_sweep.csv")
    with csv_path.open("w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)

    print(f"{args.vbatt:g} V cell, {args.packs} pack(s), "
          f"B1 {args.i1*1e3:.0f} mA + B2 {args.i2*1e3:.0f} mA")
    print(f"RS1 {rs1_at(25)*1e3:.2f} mOhm (39.24 copper + 100 fuse)   "
          f"RS2 {RS2*1e3:.2f} mOhm (126.1 mm, equiv 0.95)   "
          f"RS3 {RS3*1e3:.2f} mOhm (103.6 mm, abstracted)")
    hdr = (f"{'Tamb':>5} {'Icell':>7} {'VCC':>7} {'@J5':>7} {'@U4':>7} "
           f"{'eta':>6} {'RS1':>6} {'Q1':>6} {'Q3':>6} {'Q4':>6} {'RS2':>6} "
           f"{'RS3':>6} {'TjQ4':>6}")
    print(hdr)
    print("-" * len(hdr))
    for r in rows:
        print(f"{r['temp']:5.0f} {r['icell31']*1e3:7.1f} {r['vvcc31']:7.3f} "
              f"{r['vload1_31']:7.3f} {r['vload2_31']:7.3f} {r['eta31']:6.2f} "
              f"{r['prs1']*1e3:6.1f} {r['pq1']*1e3:6.1f} {r['pq3']*1e3:6.1f} "
              f"{r['pq4']*1e3:6.1f} {r['prs2']*1e3:6.1f} {r['prs3']*1e3:6.1f} "
              f"{r['tj_q4']:6.1f}")
    print("\nIcell in mA, voltages in V, losses in mW, Tj first-order (125 C/W)")


if __name__ == "__main__":
    main()
