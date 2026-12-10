"""Stress condition vs the ordinary operating point.

Two panels, both swept over the five ambients:
  left   the rail at J5, against the WS2812B floor and the load brown-out knee
  right  Q4 junction against the 125 C target and the 150 C rating

Usage:
    python Hardware/Simulation/tools/make_stress_figure.py
"""
from __future__ import annotations

import csv
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parents[3]
RESULTS = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power" / "results"

plt.rcParams.update({"figure.dpi": 160, "font.size": 8.5,
                     "axes.titlesize": 9.5, "axes.titleweight": "bold",
                     "axes.spines.top": False, "axes.spines.right": False,
                     "axes.edgecolor": "#666666", "grid.color": "#dedede",
                     "grid.linewidth": 0.6, "legend.frameon": False})

NORMAL = RESULTS / "corrected_sweep.csv"
STRESS = RESULTS / "sweep_stress_3.7V_1300+800mA.csv"


def load(path: Path):
    with path.open(encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    return [{k: float(v) for k, v in r.items()} for r in rows]


def main() -> None:
    norm = load(NORMAL)
    strs = load(STRESS)

    fig, (ax, ax2) = plt.subplots(1, 2, figsize=(9.4, 3.5))

    for rows, colour, label, marker in (
            (norm, "#1f4e79", "4.2 V cell, 1.60 A (1.30 + 0.30)", "s"),
            (strs, "#b0392c", "3.7 V cell, 2.10 A (1.30 + 0.80)", "o")):
        xs = [r["temp"] for r in rows]
        ys = [r["vload1_31"] for r in rows]
        ax.plot(xs, ys, marker=marker, color=colour, label=label, lw=1.9, ms=5)

    ax.axhline(3.3, color="#d9534f", lw=1.2, ls="--")
    ax.text(57, 3.33, "WS2812B floor ≈3.3 V", color="#a33", fontsize=7.5)
    ax.axhspan(0, 1.5, color="#d9534f", alpha=0.06)
    ax.text(25.4, 1.58, "load brown-out knee 1.5 V", color="#a33", fontsize=7.5)
    ax.set_ylim(1.2, 4.0)
    ax.set_xlabel("ambient (°C)")
    ax.set_ylabel("V at J5 (V)")
    ax.set_xticks([25, 40, 50, 70, 80])
    ax.grid(True)
    ax.legend(loc="lower left", fontsize=7.4)
    ax.set_title("The rail at the strip")

    for rows, colour, label, marker in (
            (norm, "#1f4e79", "4.2 V / 1.60 A", "s"),
            (strs, "#b0392c", "3.7 V / 2.10 A", "o")):
        xs = [r["temp"] for r in rows]
        ys = [r["tj_q4"] for r in rows]
        ax2.plot(xs, ys, marker=marker, color=colour, label=label, lw=1.9, ms=5)
    for y, txt, ls in ((125, "125 °C target", ":"), (150, "150 °C rating", "--")):
        ax2.axhline(y, color="#8a8a8a", lw=1.1, ls=ls)
        ax2.text(25.4, y + 4, txt, color="#555555", fontsize=7.2)
    ax2.set_xlabel("ambient (°C)")
    ax2.set_ylabel("Q4 junction, first order (°C)")
    ax2.set_xticks([25, 40, 50, 70, 80])
    ax2.set_ylim(0, 240)
    ax2.grid(True)
    ax2.legend(loc="upper left", fontsize=7.4)
    ax2.set_title("Q4 at each operating point")

    fig.tight_layout()
    fig.savefig(RESULTS / "fig8_stress.png", bbox_inches="tight")
    print("wrote", RESULTS / "fig8_stress.png")

    print("\nstress point, detail")
    print(f"{'Tamb':>5} {'Icell':>7} {'VCC':>6} {'@J5':>6} {'@U5':>6} {'eta':>6} {'TjQ4':>6}")
    for r in strs:
        print(f"{r['temp']:5.0f} {r['icell31']*1e3:7.1f} {r['vvcc31']:6.3f} "
              f"{r['vload1_31']:6.3f} {r['vload2_31']:6.3f} {r['eta31']:6.1f} "
              f"{r['tj_q4']:6.1f}")


if __name__ == "__main__":
    main()
