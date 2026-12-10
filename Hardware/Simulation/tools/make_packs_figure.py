"""One pack or two, at both operating points.

Left:  the rail at J5 against the WS2812B floor.
Right: efficiency, cell EMF to the two loads.

Usage:
    python Hardware/Simulation/tools/make_packs_figure.py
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

SERIES = (
    ("corrected_sweep.csv", "#1f4e79", "4.2 V, 1.60 A — one pack", "s", "-"),
    ("sweep_corrected_2packs.csv", "#2e8b57", "4.2 V, 1.60 A — two packs", "s", "--"),
    ("sweep_stress_3.7V_1300+800mA.csv", "#b0392c", "3.7 V, 2.10 A — one pack", "o", "-"),
    ("sweep_stress_3.7V_1300+800mA_2packs.csv", "#e08a3c",
     "3.7 V, 2.10 A — two packs", "o", "--"),
)


def load(name: str):
    with (RESULTS / name).open(encoding="utf-8") as fh:
        return [{k: float(v) for k, v in r.items()} for r in csv.DictReader(fh)]


def main() -> None:
    fig, (ax, ax2) = plt.subplots(1, 2, figsize=(9.6, 3.6))

    for name, colour, label, marker, ls in SERIES:
        rows = load(name)
        xs = [r["temp"] for r in rows]
        ax.plot(xs, [r["vload1_31"] for r in rows], marker=marker, color=colour,
                ls=ls, lw=1.8, ms=5, label=label)
        ax2.plot(xs, [r["eta31"] for r in rows], marker=marker, color=colour,
                 ls=ls, lw=1.8, ms=5, label=label)

    ax.axhline(3.3, color="#d9534f", lw=1.2, ls="--")
    ax.text(26, 3.32, "WS2812B floor ≈3.3 V", color="#a33", fontsize=7.4)
    ax.set_ylim(1.8, 3.9)
    ax.set_xlabel("ambient (°C)")
    ax.set_ylabel("V at J5 (V)")
    ax.set_xticks([25, 40, 50, 70, 80])
    ax.grid(True)
    ax.set_title("The rail at the strip")
    ax.legend(loc="lower left", fontsize=6.8)

    ax2.set_xlabel("ambient (°C)")
    ax2.set_ylabel("efficiency, cell EMF → loads (%)")
    ax2.set_xticks([25, 40, 50, 70, 80])
    ax2.grid(True)
    ax2.set_title("Efficiency")
    ax2.set_ylim(45, 90)
    ax2.legend(loc="lower left", fontsize=6.8)

    fig.tight_layout()
    fig.savefig(RESULTS / "fig9_packs.png", bbox_inches="tight")
    print("wrote", RESULTS / "fig9_packs.png")

    print("\nV(J5) and efficiency, one pack -> two packs")
    for tag, a, b in (("4.2 V / 1.60 A", "corrected_sweep.csv",
                       "sweep_corrected_2packs.csv"),
                      ("3.7 V / 2.10 A", "sweep_stress_3.7V_1300+800mA.csv",
                       "sweep_stress_3.7V_1300+800mA_2packs.csv")):
        ra, rb = load(a), load(b)
        print(f"  {tag}")
        for x, y in zip(ra, rb):
            print(f"    {x['temp']:3.0f} C  {x['vload1_31']:.3f} -> {y['vload1_31']:.3f} V"
                  f"  ({1000*(y['vload1_31']-x['vload1_31']):+.0f} mV)"
                  f"   eta {x['eta31']:.1f} -> {y['eta31']:.1f} %"
                  f"   Tj {x['tj_q4']:.0f} -> {y['tj_q4']:.0f} C")


if __name__ == "__main__":
    main()
