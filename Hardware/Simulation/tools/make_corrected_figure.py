"""The 100 ms event sequence of the corrected deck, as waveforms.

Top panel: the rails the two loads actually see (after RS2 and RS3) plus VCC.
Bottom panel: pack current, with the button, latch, load and USB windows marked.

Usage:
    python Hardware/Simulation/tools/make_corrected_figure.py
"""
from __future__ import annotations

import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from read_ltraw import read_raw  # noqa: E402

OUT = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power"
RAW = OUT / "simS_corrected_25C.raw"
RESULTS = OUT / "results"

plt.rcParams.update({
    "figure.dpi": 160, "font.size": 8.5,
    "axes.titlesize": 10, "axes.titleweight": "bold",
    "axes.edgecolor": "#666666", "axes.spines.top": False,
    "axes.spines.right": False, "grid.color": "#dedede", "grid.linewidth": 0.6,
    "legend.frameon": False,
})


def main() -> None:
    if not RAW.exists():
        # the .raw is ~97 MB, so it is not kept in the tree; re-run the known-good
        # deck to regenerate it, then remove it again at the end of this script.
        import subprocess
        from gen_corrected_case import LTSPICE
        subprocess.run([str(LTSPICE), "-b", RAW.with_suffix(".cir").name],
                       cwd=RAW.parent, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    _, raw = read_raw(RAW)
    # LTspice writes node names upper-case in some versions; fold the case.
    d = {k.lower(): v for k, v in raw.items()}
    t = d["time"] * 1e3
    keep = t <= 80
    t = t[keep]
    get = lambda k: d[k][keep]

    fig, (ax, ax2) = plt.subplots(2, 1, figsize=(7.6, 5.2), sharex=True,
                                  gridspec_kw={"height_ratios": [2.1, 1]})

    ax.axvspan(30, 70, color="#1f4e79", alpha=0.06, zorder=0)
    ax.plot(t, get("v(nbatt)"), color="#8a5a2b", lw=1.6,
            label="V after RS1 (Q1 source)")
    ax.plot(t, get("v(vcc)"), color="#1f4e79", lw=1.8, label="VCC (Q4 drain)")
    ax.plot(t, get("v(nj5)"), color="#2e8b57", lw=1.6,
            label="at J5 / U4, after RS2 (1.60 A)")
    ax.plot(t, get("v(nc25)"), color="#b0393c", lw=1.4,
            label="at C25 / U5, after RS3 (0.30 A)")
    ax.plot(t, get("v(vusb)"), color="#7f7f7f", lw=1.0, ls="--",
            label="V(VUSB), the gate node")

    ax.set_ylabel("volts")
    ax.set_ylim(-0.2, 4.9)
    ax.grid(True)
    ax.legend(loc="lower right", ncol=2, fontsize=7.4)
    ax.set_title("Corrected deck, 25 °C — one battery, RS1/RS2/RS3, "
                 "two load pulses")

    for x, lab in ((10, "button"), (20, "latch"), (30, "load on"),
                   (50, "USB in"), (60, "USB out"), (70, "load off"),
                   (75, "shutdown")):
        ax.axvline(x, color="#9a9a9a", lw=0.7, ls=":", zorder=0)
        ax.text(x, 4.72, lab, rotation=90, ha="right", va="top", fontsize=6.2,
                color="#777777")
    for x, lab, colour in ((31, "31 ms  battery", "#2e8b57"),
                           (56, "56 ms  USB", "#b0393c")):
        ax.axvline(x, color=colour, lw=0.9, ls=(0, (1, 2)))
        ax.text(x + 0.6, 2.55, lab, rotation=90, ha="left", va="center",
                fontsize=6.4, color=colour)

    ax2.axvspan(30, 70, color="#1f4e79", alpha=0.06, zorder=0)
    ax2.plot(t, get("i(v1)") * -1, color="#1f4e79", lw=1.4,
             label="pack current, −I(V1)")
    ax2.set_ylabel("amps")
    ax2.set_xlabel("time (ms)")
    ax2.grid(True)
    ax2.set_xlim(0, 80)
    ax2.legend(loc="upper right", fontsize=7.4)
    # read the peak out of the data so the label cannot drift from the run
    ipk = float(np.max(get("i(v1)")[t < 12] * -1))
    ax2.annotate(f"button press charges C25:\n{ipk:.2f} A peak",
                 xy=(10.3, ipk), xytext=(14, ipk * 0.78), fontsize=7,
                 arrowprops=dict(arrowstyle="->", color="#555555", lw=0.8))
    ax2.annotate("1.60 A steady\non the battery",
                 xy=(40, 1.6), xytext=(41, 2.9), fontsize=7,
                 arrowprops=dict(arrowstyle="->", color="#555555", lw=0.8))

    fig.tight_layout()
    fig.savefig(RESULTS / "fig6_corrected_pulses.png", bbox_inches="tight")
    print("wrote", RESULTS / "fig6_corrected_pulses.png")


if __name__ == "__main__":
    main()
