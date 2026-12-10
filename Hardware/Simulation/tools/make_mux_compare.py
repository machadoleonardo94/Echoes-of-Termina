"""Discrete Q3/Q4 + D1 against the LM66200, across the workable envelope.

Envelope: 100 mA to 2000 mA of load, 10 to 45 °C.  Higher loads and temperatures
are run for documentation only and are marked as such.

Both builds carry two 2000 mAh cells at 100 mOhm, RS1/RS4 to Q1, and the same
RS2/RS3 and load split.  The mux build replaces Q3 + Q4 + D1 with two ideal
diodes of 40 mOhm (see gen_corrected_case.deck(mux=True)).

Usage:
    python Hardware/Simulation/tools/make_mux_compare.py            # run + plot
    python Hardware/Simulation/tools/make_mux_compare.py --plot     # replot only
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

CASES = OUT / "mux_compare"
RESULTS = OUT / "results"
TEMPS = (10, 25, 45)                       # the envelope
DOC_TEMPS = (60, 80)                       # documentation only
LOADS = ([0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0]
         + [1.2, 1.4, 1.6, 1.7, 1.8, 2.0])
DOC_LOAD = 2.0
SPLIT = (1250.0, 450.0)
TYPICAL = 1.700

plt.rcParams.update({"figure.dpi": 160, "font.size": 8.5,
                     "axes.titlesize": 9.5, "axes.titleweight": "bold",
                     "axes.spines.top": False, "axes.spines.right": False,
                     "axes.edgecolor": "#666666", "grid.color": "#dedede",
                     "grid.linewidth": 0.6, "legend.frameon": False})


def run_one(total: float, temp: float, mux: bool) -> dict | None:
    i1 = total * SPLIT[0] / sum(SPLIT)
    i2 = total * SPLIT[1] / sum(SPLIT)
    tag = f"{total*1000:.0f}mA_{temp}C_{'mux' if mux else 'dis'}"
    path = CASES / f"M_{tag}.cir"
    txt = deck(temp, VBATT, i1, i2, packs=2, mux=mux).replace(
        ".lib models\\", ".lib ..\\models\\")
    path.write_text(txt, encoding="cp1252")
    subprocess.run([str(LTSPICE), "-b", path.name], cwd=path.parent,
                   check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    log = path.with_suffix(".log").read_text(encoding="utf-8", errors="replace")
    m = {k: float(v) for k, v in
         re.findall(r"^(\w+):\s+.*=\s*([-+\d.eE]+)", log, re.M)}
    for ext in (".raw", ".db", ".op.raw"):
        path.with_suffix(ext).unlink(missing_ok=True)
    if "pout31" not in m or "pout56" not in m:
        return None
    mx = m.get("pmux31")
    return {
        "load": total, "temp": temp, "build": "mux" if mux else "discrete",
        "eta_cell": 100 * m["pout31"] / (VBATT * m["icell31"]),
        "eta_usb": 100 * m["pout56"] / (5.0 * m["iusb56"]),
        "vcc_cell": m["vvcc31"], "v_j5_cell": m["vload1_31"],
        "v_j5_usb": m["vload1_56"], "vcc_usb": m["vvcc56"],
        "p_switch": (mx if mx is not None else m.get("pq3", 0) + m.get("pq4", 0)),
        "p_rs1": m["prs1"], "p_rs2": m["prs2"], "p_rs3": m["prs3"],
        "tj_q4": temp + 125 * m.get("pq4", 0.0),
        "icell": m["icell31"],
    }


def collect() -> list[dict]:
    CASES.mkdir(parents=True, exist_ok=True)
    rows = []
    for mux in (False, True):
        for temp in TEMPS:
            for load in LOADS:
                r = run_one(load, temp, mux)
                if r:
                    rows.append(r)
                    print(f"  {r['build']:8} {temp:2.0f} C {load:4.1f} A  "
                          f"cell {r['eta_cell']:5.2f} %", flush=True)
        for temp in DOC_TEMPS:
            r = run_one(DOC_LOAD, temp, mux)
            if r:
                rows.append(r)
                print(f"  {r['build']:8} {temp:2.0f} C {DOC_LOAD:4.1f} A  "
                      f"cell {r['eta_cell']:5.2f} %   (documentation)", flush=True)
    with (RESULTS / "mux_compare.csv").open("w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    return rows


def load_csv() -> list[dict]:
    with (RESULTS / "mux_compare.csv").open(encoding="utf-8") as fh:
        return [{k: (v if k == "build" else float(v)) for k, v in r.items()}
                for r in csv.DictReader(fh)]


def plot(rows: list[dict]) -> None:
    fig, axes = plt.subplots(1, 2, figsize=(9.6, 3.9), sharey=True)
    for ax, temp in zip(axes, (10, 45)):
        for build, colour, label, marker in (
                ("discrete", "#b0392c", "Q3+Q4+D1 (discrete)", "o"),
                ("mux", "#1f4e79", "LM66200", "s")):
            sel = [r for r in rows if r["temp"] == temp and r["build"] == build
                   and r["load"] <= 2.0]
            ax.plot([r["load"] for r in sel], [r["eta_cell"] for r in sel],
                    marker=marker, ms=4, lw=1.8, color=colour, label=label)
        ax.axvline(TYPICAL, color="#666666", lw=0.9, ls="--")
        ax.text(TYPICAL + 0.03, 78, "typical\n1.70 A", fontsize=6.8, color="#555555")
        ax.set_xlim(0, 2.05)
        ax.set_ylim(76, 100)
        ax.set_xticks([0.5, 1.0, 1.5, 2.0])
        ax.set_xlabel("total load current (A)")
        ax.grid(True)
        ax.set_title(f"{temp} °C")
        if temp == 10:
            ax.set_ylabel("efficiency, cells → loads (%)")
        ax.legend(loc="lower left", fontsize=7.6)

    fig.suptitle("Battery path, two 2000 mAh cells — discrete mux vs LM66200 "
                 "(envelope 0.1–2.0 A, 10–45 °C)", fontsize=9.2, y=1.02)
    fig.tight_layout()
    fig.savefig(RESULTS / "fig11_mux_compare.png", bbox_inches="tight")
    print("\nwrote", RESULTS / "fig11_mux_compare.png")

    print(f"\nat the typical {TYPICAL:.2f} A")
    print(f"{'Tamb':>5} {'discrete':>9} {'LM66200':>9} {'gain':>6} "
          f"{'V(J5) dis':>10} {'V(J5) mux':>10} {'Tj dis':>7}")
    for temp in TEMPS:
        d = next(r for r in rows if r["temp"] == temp and r["build"] == "discrete"
                 and abs(r["load"] - TYPICAL) < 1e-9)
        mx = next(r for r in rows if r["temp"] == temp and r["build"] == "mux"
                  and abs(r["load"] - TYPICAL) < 1e-9)
        print(f"{temp:5.0f} {d['eta_cell']:8.2f}% {mx['eta_cell']:8.2f}% "
              f"{mx['eta_cell']-d['eta_cell']:+5.2f} "
              f"{d['v_j5_cell']:10.3f} {mx['v_j5_cell']:10.3f} {d['tj_q4']:7.0f}")

    print("\ndocumentation points, 2.0 A")
    for temp in DOC_TEMPS:
        for build in ("discrete", "mux"):
            r = [x for x in rows if x["temp"] == temp and x["build"] == build
                 and abs(x["load"] - DOC_LOAD) < 1e-9]
            if r:
                r = r[0]
                print(f"  {temp:3.0f} C {build:9} eta {r['eta_cell']:5.1f} %  "
                      f"V(J5) {r['v_j5_cell']:.3f}  Tj {r['tj_q4']:5.0f} C  "
                      f"switch {r['p_switch']*1e3:5.0f} mW")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--plot", action="store_true")
    args = ap.parse_args()
    rows = load_csv() if args.plot else collect()
    plot(rows)


if __name__ == "__main__":
    main()
