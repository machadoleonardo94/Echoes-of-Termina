"""Draw the two modelled circuits as block diagrams.

The decks are netlists, so this is the picture of what they contain: the series
chain from the cell to the strip (sim A) and the three-way load split (sim B),
with every resistance that is in the model and its value.

Usage:
    python Hardware/Simulation/tools/make_circuit_figures.py
"""
from __future__ import annotations

from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch

ROOT = Path(__file__).resolve().parents[3]
RESULTS = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power" / "results"

plt.rcParams.update({"font.size": 8, "font.family": "DejaVu Sans"})
C_EDGE = "#1f4e79"
C_TXT = "#222222"
C_MUTED = "#5c5c5c"


def box(ax, x, y, w, h, title, sub="", colour="#eef3f8", edge=C_EDGE, fs=7.6):
    ax.add_patch(FancyBboxPatch((x, y), w, h,
                                boxstyle="round,pad=0.015,rounding_size=0.06",
                                linewidth=1.1, edgecolor=edge, facecolor=colour,
                                zorder=2))
    ax.text(x + w / 2, y + h * 0.64, title, ha="center", va="center",
            fontsize=fs, color=C_TXT, fontweight="bold", zorder=3)
    if sub:
        ax.text(x + w / 2, y + h * 0.27, sub, ha="center", va="center",
                fontsize=6.3, color=C_MUTED, zorder=3, linespacing=1.25)


def fig_a() -> None:
    fig, ax = plt.subplots(figsize=(10.2, 3.9))
    ax.set_xlim(0, 10.9)
    ax.set_ylim(0, 3.9)
    ax.axis("off")

    chain = [
        ("cell", "4.2 V\n100 mΩ · 100 nH"),
        ("F1 ‖ F2", "2 A PPTC\n50 mΩ"),
        ("+BATT", "58 mm\n36 mΩ"),
        ("Q1", "AO3401\nlatch on"),
        ("V_EN", "4 mm\n2.4 mΩ"),
        ("Q3", "AO3401\npair"),
        ("MID", "7 mm\n4.6 mΩ"),
        ("Q4", "AO3401\npair"),
        ("VCC", "147 mm\n82 mΩ"),
        ("J5", "block + wire\n40 mΩ"),
    ]
    w, gap, y, h = 0.86, 0.12, 1.30, 0.78
    x = 0.30
    for i, (t, s) in enumerate(chain):
        box(ax, x, y, w, h, t, s)
        x += w + gap
    end = x - gap

    # the load
    ax.annotate("", xy=(x + 0.42, y + h / 2), xytext=(end + 0.04, y + h / 2),
                arrowprops=dict(arrowstyle="->", color="#333333", lw=1.3))
    ax.text(x + 0.10, y + h / 2 + 0.16, "28 px\n(1.7 A)", ha="left", va="bottom",
            fontsize=6.8, color="#333333")

    # ground return
    ax.plot([0.30 + w / 2, 0.30 + w / 2], [y, 0.62], color="#333333", lw=1.3)
    ax.plot([0.30 + w / 2, 9.55], [0.62, 0.62], color="#333333", lw=1.3)
    ax.plot([9.55, 9.55], [0.62, y], color="#333333", lw=1.3)
    ax.plot(9.55, y, "o", color="#333333", ms=4)
    ax.text(4.9, 0.50, "GND: 46 395 mm² pour on both layers, < 1 mΩ",
            ha="center", va="top", fontsize=6.5, color=C_MUTED)

    # gate bias, called out above the pair
    box(ax, 3.18, 2.52, 3.84, 0.76, "D1 SS34 (reverse) + R39 470 Ω",
        "D1 leakage lifts V(VUSB) with temperature\nR39 is the only path down",
        colour="#fdf3e7", edge="#b0393c", fs=7.4)
    for tx in (4.55 + w / 2, 5.45 + w / 2):
        ax.annotate("", xy=(tx, y + h), xytext=(tx, 2.52),
                    arrowprops=dict(arrowstyle="-", color="#b0393c", lw=0.9,
                                    linestyle=(0, (2, 2))))
    ax.text(5.08, 3.45, "Q3 and Q4 gates sit on this node — it is the whole "
                        "temperature mechanism",
            ha="center", fontsize=7.2, color="#8a5a2b")

    ax.text(0.30, 3.62, "SIM A", fontsize=10.5, fontweight="bold", color=C_EDGE)
    ax.text(0.30, 0.10, "every series resistance above is in the deck; the load is one "
                        "current sink at the terminal block",
            fontsize=6.6, color=C_MUTED)
    fig.tight_layout()
    fig.savefig(RESULTS / "fig0_circuit_a.png", bbox_inches="tight", dpi=160)
    plt.close(fig)


def fig_b() -> None:
    fig, ax = plt.subplots(figsize=(10.2, 4.0))
    ax.set_xlim(0, 10.2)
    ax.set_ylim(0, 4.0)
    ax.axis("off")

    # source, compressed
    head = [("cell", "4.2 V · 100 mΩ"), ("F1 ‖ F2", "50 mΩ"),
            ("Q1 · Q3/Q4", "470 Ω bleed"), ("VCC", "Q4 drain")]
    w, gap, y0, h = 1.02, 0.14, 3.05, 0.60
    x = 0.30
    for t, s in head:
        box(ax, x, y0, w, h, t, s, fs=7.2)
        x += w + gap
    node_x = x - gap + 0.34

    ax.plot([x - gap, node_x], [y0 + h / 2, y0 + h / 2], color="#333333", lw=1.3)
    ax.plot(node_x, y0 + h / 2, "o", color="#333333", ms=6)
    ax.text(node_x, y0 + h / 2 + 0.14, "load node", ha="center", fontsize=6.8,
            color="#333333")

    rows = [
        (2.10, "LED rail → J5", "82 mΩ PCB + 40 mΩ block · 1.70 A", "#eaf5ea", "#2e8b57"),
        (1.30, "speaker L → U6", "101 mΩ feed trace · 0.15 A", "#fdf3e7", "#b0393c"),
        (0.50, "speaker R → U7", "122 mΩ feed via DF13 · 0.15 A",
         "#fdf3e7", "#b0393c"),
    ]
    for yb, name, detail, fill, edge in rows:
        ax.plot([node_x, node_x], [y0 + h / 2, yb + 0.30], color="#333333", lw=1.3)
        ax.plot([node_x, node_x + 0.42], [yb + 0.30, yb + 0.30], color="#333333", lw=1.3)
        box(ax, node_x + 0.42, yb, 2.55, 0.60, name, detail, colour=fill, edge=edge,
            fs=7.2)
        ax.plot([node_x + 2.97, 8.30], [yb + 0.30, yb + 0.30], color="#333333", lw=1.3)

    # terminals
    box(ax, 8.30, 2.10, 0.95, 0.60, "strip", "28 px", colour="#eaf5ea",
        edge="#2e8b57", fs=7.4)
    for yb, amp in ((1.30, "U6"), (0.50, "U7")):
        box(ax, 8.30, yb, 0.95, 0.60, amp, "MAX98357A\n90 %", colour="#fdf3e7",
            edge="#b0393c", fs=7.4)
        ax.annotate("", xy=(9.75, yb + 0.30), xytext=(9.25, yb + 0.30),
                    arrowprops=dict(arrowstyle="->", color="#b0393c", lw=1.2))
        ax.text(9.80, yb + 0.30, "4 Ω coil\n0.44 W", ha="left", va="center",
                fontsize=6.5, color=C_MUTED)

    ax.text(0.30, 3.78, "SIM B", fontsize=10.5, fontweight="bold", color=C_EDGE)
    ax.text(0.30, 0.10, "each amplifier is a 90 % converter: its output copper "
                        "(2 × 21.5 mΩ + contacts) sits in series with the 4 Ω coil, "
                        "and its 10 % is drawn at the local rail",
            fontsize=6.6, color=C_MUTED)
    fig.tight_layout()
    fig.savefig(RESULTS / "fig0_circuit_b.png", bbox_inches="tight", dpi=160)
    plt.close(fig)


if __name__ == "__main__":
    fig_a()
    fig_b()
    print("wrote", RESULTS / "fig0_circuit_a.png")
    print("wrote", RESULTS / "fig0_circuit_b.png")
