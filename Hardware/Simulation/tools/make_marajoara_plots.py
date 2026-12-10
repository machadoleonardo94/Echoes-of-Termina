"""Figures for the Marajoara V3 power-path study.

Reads ``results/matrix.csv`` and writes the PNGs next to it.

    fig1_efficiency.png    efficiency vs load, reference vs board, 25/50/80 C
    fig2_loss_breakdown.png  where the watts go at 2 A / 50 C
    fig3_rail.png         the rail the strip actually sees
    fig4_tj.png           Q4 junction map, reference vs board
    fig5_speaker.png      the speaker branch: coil, output copper, amplifier

Usage:
    python Hardware/Simulation/tools/make_marajoara_plots.py
"""
from __future__ import annotations

import csv
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.patches import Patch

ROOT = Path(__file__).resolve().parents[3]
RESULTS = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power" / "results"

TEMPS = (25, 40, 50, 70, 80)
LOADS = (1.0, 1.5, 2.0, 2.5)

C_R = "#b0392b"      # reference model
C_A = "#1f4e79"      # board
C_B = "#2e8b57"      # board + speakers
C_GRID = "#d8d8d8"
C_LIMIT = "#8a8a8a"

plt.rcParams.update({
    "figure.dpi": 150,
    "font.size": 9,
    "axes.titlesize": 10,
    "axes.titleweight": "bold",
    "axes.edgecolor": "#666666",
    "axes.labelcolor": "#222222",
    "axes.spines.top": False,
    "axes.spines.right": False,
    "grid.color": C_GRID,
    "grid.linewidth": 0.6,
    "legend.frameon": False,
})


def load_rows() -> list[dict]:
    path = RESULTS / "matrix.csv"
    with path.open(encoding="utf-8") as fh:
        return [{k: (v if k in ("sim",) else float(v) if v else 0.0)
                 for k, v in r.items()} for r in csv.DictReader(fh)]


def get(rows, sim, load, temp, key):
    for r in rows:
        if r["sim"] == sim and abs(r["load"] - load) < 1e-9 and r["temp"] == temp:
            return r.get(key, 0.0)
    return None


def fig_efficiency(rows) -> None:
    fig, axes = plt.subplots(1, 2, figsize=(9.2, 3.6), sharey=True)
    for ax, temp in zip(axes, (25, 80)):
        for sim, colour, label, marker in (
                ("R", C_R, "reference deck (1 k, no copper)", "o"),
                ("A", C_A, "board (470 Ω, fuse + copper)", "s"),
                ("B", C_B, "board + speaker branches", "^")):
            xs = [ld for ld in LOADS if get(rows, sim, ld, temp, "eta_cell")]
            ys = [get(rows, sim, ld, temp, "eta_cell") for ld in xs]
            ax.plot(xs, ys, marker=marker, color=colour, label=label,
                    linewidth=1.8, markersize=5)
        ax.set_title(f"{temp} °C ambient")
        ax.set_xlabel("rail load current (A)")
        ax.set_xticks(list(LOADS))
        ax.grid(True, axis="y")
        ax.set_ylim(45, 100)
        ax.axhline(0, color="k", linewidth=0)
    axes[0].set_ylabel("efficiency, cell EMF → load (%)")
    axes[0].legend(loc="lower left", fontsize=8)
    fig.suptitle("Where the 4.2 V goes: the reference deck is 5-13 points optimistic "
                 "at 25-50 °C and 3-6 points pessimistic at 80 °C",
                 fontsize=9.5, y=1.02)
    fig.tight_layout()
    fig.savefig(RESULTS / "fig1_efficiency.png", bbox_inches="tight")
    plt.close(fig)


def fig_breakdown(rows) -> None:
    cases = [("R", 2.0, 50), ("A", 2.0, 50), ("B", 2.0, 50),
             ("R", 2.5, 80), ("A", 2.5, 80)]
    labels = []
    parts = [("FETs (Q1+Q3/Q4)", "pq1", "pq3", "pq4"),
             ("fuse", "pfuse"),
             ("board copper", "p_copper"),
             ("gate bleed", "pbleed"),
             ("amp + speaker copper", "p_amp_loss", "p_speaker_trace", "pfeedl", "pfeedr")]
    colours = ["#b0392b", "#e08a3c", "#1f4e79", "#7f9dc0", "#2e8b57"]

    fig, ax = plt.subplots(figsize=(8.4, 3.8))
    bottom = np.zeros(len(cases))
    for (label, *keys), colour in zip(parts, colours):
        vals = np.array([sum(get(rows, s, ld, t, k) or 0 for k in keys)
                         for s, ld, t in cases])
        if vals.max() <= 0:
            continue
        ax.bar(range(len(cases)), vals, bottom=bottom, label=label,
               color=colour, width=0.62, edgecolor="white", linewidth=0.6)
        bottom += vals
    for i, (s, ld, t) in enumerate(cases):
        delivered = get(rows, s, ld, t, "p_useful" if s == "B" else "pload")
        total = delivered + bottom[i]
        ax.text(i, bottom[i] + 0.12, f"{delivered:.2f} W\ndelivered",
                ha="center", va="bottom", fontsize=7.5, color="#333333")
        name = {"R": "ref", "A": "board", "B": "board+spk"}[s]
        labels.append(f"{name}\n{ld:g} A / {t} °C\n"
                      f"η {100*delivered/total:.0f} %")
    ax.set_xticks(range(len(cases)))
    ax.set_xticklabels(labels)
    ax.set_ylabel("loss (W)")
    ax.set_ylim(0, max(bottom) * 1.35)
    ax.grid(True, axis="y")
    ax.legend(ncol=3, fontsize=8, loc="upper left")
    ax.set_title("Loss budget — the copper, not the MOSFETs, is what the "
                 "reference model leaves out")
    fig.tight_layout()
    fig.savefig(RESULTS / "fig2_loss_breakdown.png", bbox_inches="tight")
    plt.close(fig)


def fig_rail(rows) -> None:
    fig, ax = plt.subplots(figsize=(6.6, 3.8))
    cmap = plt.get_cmap("viridis")
    for i, temp in enumerate(TEMPS):
        xs = [ld for ld in LOADS if get(rows, "A", ld, temp, "vload")]
        ys = [get(rows, "A", ld, temp, "vload") for ld in xs]
        ax.plot(xs, ys, marker="o", markersize=5, linewidth=1.8,
                color=cmap(i / (len(TEMPS) - 1)), label=f"{temp} °C")
    ax.axhspan(3.0, 3.3, color="#d9534f", alpha=0.10)
    ax.axhline(3.3, color="#d9534f", linewidth=1.2, linestyle="--")
    ax.text(1.02, 3.32, "WS2812B floor ≈3.3 V", color="#a33", fontsize=8)
    ax.axhline(3.7, color=C_LIMIT, linewidth=1.2, linestyle=":")
    ax.text(1.02, 3.72, "firmware guard floor 3.7 V", color="#555", fontsize=8)
    ax.set_xlabel("rail load current (A)")
    ax.set_ylabel("V at the strip terminal block (V)")
    ax.set_xticks(list(LOADS))
    ax.set_ylim(2.2, 4.05)
    ax.grid(True)
    ax.legend(title="ambient", fontsize=8, title_fontsize=8, loc="lower left")
    ax.set_title("The rail the strip actually sees (sim A, 470 Ω build)")
    fig.tight_layout()
    fig.savefig(RESULTS / "fig3_rail.png", bbox_inches="tight")
    plt.close(fig)


def fig_tj(rows) -> None:
    fig, axes = plt.subplots(1, 2, figsize=(9.0, 3.4), sharey=True)
    for ax, sim, title in ((axes[0], "R", "reference deck (1 k bleed)"),
                           (axes[1], "A", "board (470 Ω bleed + copper)")):
        grid = np.array([[get(rows, sim, ld, t, "tj_q4") or np.nan for t in TEMPS]
                         for ld in LOADS])
        im = ax.imshow(grid, cmap="RdYlGn_r", vmin=25, vmax=320, aspect="auto")
        ax.set_xticks(range(len(TEMPS)))
        ax.set_xticklabels([f"{t}" for t in TEMPS])
        ax.set_yticks(range(len(LOADS)))
        ax.set_yticklabels([f"{ld:g} A" for ld in LOADS])
        ax.set_xlabel("ambient (°C)")
        ax.set_title(title)
        for i in range(len(LOADS)):
            for j in range(len(TEMPS)):
                v = grid[i, j]
                if np.isnan(v):
                    continue
                txt = f"{v:.0f}"
                ax.text(j, i, txt, ha="center", va="center", fontsize=8,
                        color="white" if v > 150 else "#222222",
                        fontweight="bold" if v > 150 else "normal")
    axes[0].set_ylabel("load current")
    cb = fig.colorbar(im, ax=axes, fraction=0.03, pad=0.02)
    cb.set_label("Q4 junction, first order (°C)")
    fig.suptitle("Q4 junction (Tamb + 125 °C/W · P).  "
                 "The 1 k bleed collapses above 50 °C; 470 Ω holds to ~70 °C.",
                 fontsize=9.5, y=1.04)
    fig.savefig(RESULTS / "fig4_tj.png", bbox_inches="tight")
    plt.close(fig)


def fig_speaker(rows) -> None:
    temp = 50
    xs = list(LOADS)
    coil = [get(rows, "B", ld, temp, "p_coil") for ld in xs]
    amp = [get(rows, "B", ld, temp, "p_amp_loss") for ld in xs]
    trace = [get(rows, "B", ld, temp, "p_speaker_trace") for ld in xs]
    feed = [(get(rows, "B", ld, temp, "pfeedl") or 0)
            + (get(rows, "B", ld, temp, "pfeedr") or 0) for ld in xs]

    fig, (ax, ax2) = plt.subplots(1, 2, figsize=(9.2, 3.4),
                                  gridspec_kw={"width_ratios": [1.25, 1]})
    x = np.arange(len(xs))
    w = 0.62
    b1 = np.array(coil)
    b2 = np.array(amp)
    b3 = np.array(trace)
    b4 = np.array(feed)
    ax.bar(x, b1, w, label="voice coil (useful)", color="#2e8b57")
    ax.bar(x, b2, w, bottom=b1, label="amplifier loss (10 %)", color="#e08a3c")
    ax.bar(x, b3, w, bottom=b1 + b2, label="output trace + contact", color="#1f4e79")
    ax.bar(x, b4, w, bottom=b1 + b2 + b3, label="VCC feed trace", color="#7f9dc0")
    ax.set_xticks(x)
    ax.set_xticklabels([f"{ld:g} A" for ld in xs])
    ax.set_xlabel("rail load current (A)")
    ax.set_ylabel("speaker branch power (W)")
    ax.grid(True, axis="y")
    ax.set_ylim(0, max(b1 + b2 + b3 + b4) * 1.34)
    ax.legend(fontsize=7.5, loc="upper left", ncol=2)
    ax.set_title("Two MAX98357A channels at 50 °C, 0.30 A of rail current")

    # only the losses: the coil power is the useful output, not a loss
    branch = [a + t + f / 2 for a, t, f in zip(amp, trace, feed)]
    total_loss = [get(rows, "B", ld, temp, "p_cell") - get(rows, "B", ld, temp, "p_useful")
                  for ld in xs]
    share = [100 * b / tot for b, tot in zip(branch, total_loss)]
    ax2.plot(xs, share, marker="o", color="#1f4e79", linewidth=1.8)
    for xi, yi in zip(xs, share):
        ax2.annotate(f"{yi:.0f} %", (xi, yi), textcoords="offset points",
                     xytext=(0, 8), ha="center", fontsize=8)
    ax2.set_ylim(0, max(share) * 1.35)
    ax2.set_xlabel("rail load current (A)")
    ax2.set_ylabel("speaker branch share of all board loss (%)")
    ax2.set_xticks(list(LOADS))
    ax2.grid(True)
    ax2.set_title("The amp's 10 % matters most at low load")
    fig.tight_layout()
    fig.savefig(RESULTS / "fig5_speaker.png", bbox_inches="tight")
    plt.close(fig)


def main() -> None:
    rows = load_rows()
    fig_efficiency(rows)
    fig_breakdown(rows)
    fig_rail(rows)
    fig_tj(rows)
    fig_speaker(rows)
    for name in ("fig1_efficiency", "fig2_loss_breakdown", "fig3_rail",
                 "fig4_tj", "fig5_speaker"):
        print("wrote", RESULTS / f"{name}.png")


if __name__ == "__main__":
    main()
