"""Efficiency against load current, for the cell path and the USB path.

The load mix is fixed at the typical one and scaled with the total:

    150 mA MCU + 300 mA left + 800 mA strip + 300 mA right + 150 mA mask
    = 1700 mA total,  B1 = 1250 mA at J5,  B2 = 450 mA at the far amp

so every point on the x axis is that same mix at a different magnitude.  Each
deck carries both sources, so one run gives both curves: the cell is sampled at
31 ms (battery, USB absent) and the USB path at 56 ms (5 V present, pack
isolated).

Efficiency is measured at the ideal source, which is the fair comparison --
P_load / (4.2 V * I_cell) on the cell, P_load / (5 V * I_usb) on USB, so the
cell's 100 mOhm and the cable's 300 mOhm are both inside.

Usage:
    python Hardware/Simulation/tools/make_efficiency_curves.py            # run + plot
    python Hardware/Simulation/tools/make_efficiency_curves.py --plot     # replot only
"""
from __future__ import annotations

import argparse
import csv
import re
import subprocess
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(__file__).resolve().parent))

from gen_corrected_case import OUT, LTSPICE, VBATT, deck  # noqa: E402

CURVES = OUT / "curves"
RESULTS = OUT / "results"
TEMPS = (25, 50)
LOADS = ([0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0]
         + [1.2, 1.4, 1.5, 1.6, 1.7, 1.8, 2.0, 2.2, 2.4])      # 0.1 .. 2.4 A
SPLIT = (1250.0, 450.0)                                      # B1, B2 at 1700 mA
TYPICAL = 1.700

plt.rcParams.update({"figure.dpi": 160, "font.size": 8.5,
                     "axes.titlesize": 9.5, "axes.titleweight": "bold",
                     "axes.spines.top": False, "axes.spines.right": False,
                     "axes.edgecolor": "#666666", "grid.color": "#dedede",
                     "grid.linewidth": 0.6, "legend.frameon": False})


def run_one(total: float, temp: float) -> dict | None:
    i1 = total * SPLIT[0] / sum(SPLIT)
    i2 = total * SPLIT[1] / sum(SPLIT)
    path = CURVES / f"E_{total*1000:.0f}mA_{temp}C.cir"
    txt = deck(temp, VBATT, i1, i2, packs=2).replace(
        ".lib models\\", ".lib ..\\models\\")
    path.write_text(txt, encoding="cp1252")
    subprocess.run([str(LTSPICE), "-b", path.name], cwd=path.parent,
                   check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    log = path.with_suffix(".log").read_text(encoding="utf-8", errors="replace")
    m = {k: float(v) for k, v in
         re.findall(r"^(\w+):\s+.*=\s*([-+\d.eE]+)", log, re.M)}
    if "pout31" not in m or "pout56" not in m:
        return None
    path.with_suffix(".raw").unlink(missing_ok=True)
    path.with_suffix(".db").unlink(missing_ok=True)
    path.with_suffix(".op.raw").unlink(missing_ok=True)
    return {
        "total": total, "temp": temp,
        "i1": i1, "i2": i2,
        "eta_cell": 100 * m["pout31"] / (VBATT * m["icell31"]),
        "eta_usb": 100 * m["pout56"] / (5.0 * m["iusb56"]),
        "vcc_cell": m["vvcc31"], "vcc_usb": m["vvcc56"],
        "v_j5_cell": m["vload1_31"], "v_j5_usb": m["vload1_56"],
        "i_cell": m["icell31"], "i_usb": m["iusb56"],
        "pout_cell": m["pout31"], "pout_usb": m["pout56"],
        "tj_q4": temp + 125.0 * m["pq4"],
    }


def collect(rerun: bool) -> list[dict]:
    CURVES.mkdir(parents=True, exist_ok=True)
    rows = []
    for temp in TEMPS:
        for total in LOADS:
            row = run_one(total, temp)
            if row is None:
                print(f"  {total:.1f} A / {temp} C  failed")
                continue
            rows.append(row)
            print(f"  {total:4.1f} A / {temp:2.0f} C   cell {row['eta_cell']:5.1f} %"
                  f"   usb {row['eta_usb']:5.1f} %", flush=True)
    with (RESULTS / "efficiency_curves.csv").open("w", newline="",
                                                  encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    return rows


def load_csv() -> list[dict]:
    with (RESULTS / "efficiency_curves.csv").open(encoding="utf-8") as fh:
        return [{k: float(v) for k, v in r.items()} for r in csv.DictReader(fh)]


def plot(rows: list[dict]) -> None:
    fig, axes = plt.subplots(1, 2, figsize=(9.6, 3.8), sharey=True)
    for ax, temp in zip(axes, TEMPS):
        sel = [r for r in rows if r["temp"] == temp]
        xs = [r["total"] for r in sel]
        ax.plot(xs, [r["eta_cell"] for r in sel], marker="o", ms=4.5, lw=1.9,
                color="#1f4e79", label="cell, 2 packs (4.2 V)")
        ax.plot(xs, [r["eta_usb"] for r in sel], marker="s", ms=4.5, lw=1.9,
                color="#b0392c", label="USB (5 V)")
        ax.axvline(TYPICAL, color="#666666", lw=1.0, ls="--")
        # mark the typical operating point on both curves
        for key, colour in (("eta_cell", "#1f4e79"), ("eta_usb", "#b0392c")):
            r = min(sel, key=lambda z: abs(z["total"] - TYPICAL))
            ax.plot([r["total"]], [r[key]], "o", ms=8, mfc="none",
                    mec=colour, mew=1.4)
        ax.text(TYPICAL + 0.04, 52, "typical\n1.70 A", fontsize=7, color="#555555")
        ax.set_xticks([0.5, 1.0, 1.5, 2.0])
        ax.set_xlim(0, 2.45)
        ax.set_ylim(45, 100)
        ax.set_xlabel("total load current (A)")
        ax.grid(True)
        ax.set_title(f"{temp} °C")
        if temp == TEMPS[0]:
            ax.set_ylabel("efficiency, source → loads (%)")
        ax.legend(loc="lower left", fontsize=7.6)

    fig.suptitle("Efficiency against load — same mix (1.25 A at J5, 0.45 A at the "
                 "far amp per 1.70 A)", fontsize=9.2, y=1.02)
    fig.tight_layout()
    fig.savefig(RESULTS / "fig10_efficiency_curves.png", bbox_inches="tight")
    print("\nwrote", RESULTS / "fig10_efficiency_curves.png")

    for temp in TEMPS:
        r = min((x for x in rows if x["temp"] == temp),
                key=lambda x: abs(x["total"] - TYPICAL))
        print(f"  {temp} °C at {r['total']:.1f} A:  cell {r['eta_cell']:.1f} % "
              f"(V(J5) {r['v_j5_cell']:.3f})   USB {r['eta_usb']:.1f} % "
              f"(V(J5) {r['v_j5_usb']:.3f})")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--plot", action="store_true", help="replot the existing CSV")
    args = ap.parse_args()
    rows = load_csv() if args.plot else collect(rerun=True)
    plot(rows)


if __name__ == "__main__":
    main()
