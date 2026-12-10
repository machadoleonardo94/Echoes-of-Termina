"""Where the 4.2 V goes, and what moves it when the ambient rises.

Reads results/corrected_sweep.csv and splits
    4.2 V  -  V(at J5)
into cell, RS1 (copper + fuse), Q1, Q3, Q4 and RS2, at each ambient, then
compares 25 C with 80 C.

This is the answer to "is the crossing temperature rise on the tracks?": no.
The copper's own coefficient is a small part of it; the FETs and the polyfuse
are the bulk.  Trace self-heating is not in the model at all — it is worth a few
degrees on RS1/RS2, i.e. one or two millivolts (see the note at the end).

Usage:
    python Hardware/Simulation/tools/decompose_sag.py
"""
from __future__ import annotations

import csv
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

ROOT = Path(__file__).resolve().parents[3]
RESULTS = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power" / "results"

plt.rcParams.update({"figure.dpi": 160, "font.size": 8.5,
                     "axes.spines.top": False, "axes.spines.right": False,
                     "axes.edgecolor": "#666666", "grid.color": "#dedede",
                     "grid.linewidth": 0.6, "legend.frameon": False})

VBATT = 4.2
I1 = 1.30
I2 = 0.30
R_FUSE_25 = 0.100
FUSE_TC = 0.012
I_MAIN = 1.60

ORDER = ["cell", "RS1 copper", "fuse", "Q1", "Q3", "Q4", "RS2"]
COLOURS = ["#9a9a9a", "#8a5a2b", "#e08a3c", "#b0392c", "#c9553f", "#d9715a", "#1f4e79"]


def main() -> None:
    rows = list(csv.DictReader((RESULTS / "corrected_sweep.csv").open(encoding="utf-8")))
    rows = [{k: float(v) for k, v in r.items()} for r in rows]

    out = []
    for r in rows:
        t = r["temp"]
        fuse_f = r["prs1"] - (r["prs1"] * 0 + 1)  # placeholder, replaced below
        rs1 = r["prs1"] / I_MAIN
        fuse = (I_MAIN ** 2 * R_FUSE_25 * (1 + FUSE_TC * (t - 25))) / I_MAIN
        d = {
            "temp": t,
            # 0.1 ohm cell, not temperature-scaled in the model
            "cell": 0.100 * I_MAIN,
            "RS1 copper": rs1 - fuse,
            "fuse": fuse,
            "Q1": r["pq1"] / I_MAIN,
            "Q3": r["pq3"] / I_MAIN,
            "Q4": r["pq4"] / I_MAIN,
            # RS2 carries both loads: it is upstream of the J5 tap
            "RS2": r["prs2"] / I_MAIN,
            "V_J5": r["vload1_31"],
            "eta": r["eta31"],
        }
        d["sum"] = sum(d[k] for k in ORDER)
        d["residual"] = VBATT - d["V_J5"] - d["sum"]
        out.append(d)

    print("drop from the 4.2 V EMF to the strip terminal block, mV")
    hdr = f"{'Tamb':>5} " + " ".join(f"{k:>10}" for k in ORDER) + f" {'V(J5)':>8}"
    print(hdr)
    print("-" * len(hdr))
    for d in out:
        print(f"{d['temp']:5.0f} " + " ".join(f"{d[k]*1e3:10.1f}" for k in ORDER)
              + f" {d['V_J5']:8.3f}")

    a, b = out[0], out[-1]
    print(f"\nfrom {a['temp']:.0f} C to {b['temp']:.0f} C the rail loses "
          f"{(a['V_J5']-b['V_J5'])*1e3:.0f} mV")
    print(f"{'element':>12} {'25 C':>8} {'80 C':>8} {'delta':>8} {'share':>7}")
    total = 0.0
    for k in ORDER:
        d = (b[k] - a[k]) * 1e3
        total += d
        print(f"{k:>12} {a[k]*1e3:8.1f} {b[k]*1e3:8.1f} {d:+8.1f} "
              f"{100*d/((a['V_J5']-b['V_J5'])*1e3):6.0f} %")
    print(f"{'total':>12} {'':8} {'':8} {total:+8.1f}")

    with (RESULTS / "sag_breakdown.csv").open("w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["temp_c"] + ORDER + ["V_J5", "eta_pct", "residual"])
        for d in out:
            w.writerow([d["temp"]] + [round(d[k], 6) for k in ORDER]
                       + [round(d["V_J5"], 6), round(d["eta"], 3),
                          round(d["residual"], 6)])

    # figure
    fig, (ax, ax2) = plt.subplots(1, 2, figsize=(9.4, 3.6),
                                  gridspec_kw={"width_ratios": [1.15, 1]})
    temps = [d["temp"] for d in out]
    bottoms = np.zeros(len(out))
    x = np.arange(len(out))
    for k, c in zip(ORDER, COLOURS):
        vals = np.array([d[k] * 1e3 for d in out])
        ax.bar(x, vals, 0.62, bottom=bottoms, label=k, color=c,
               edgecolor="white", linewidth=0.5)
        bottoms += vals
    ax.set_xticks(x)
    ax.set_xticklabels([f"{t:.0f}" for t in temps])
    ax.set_xlabel("ambient (°C)")
    ax.set_ylabel("drop from 4.2 V (mV)")
    ax.grid(True, axis="y")
    handles, labels = ax.get_legend_handles_labels()
    ax.set_title("Every millivolt from the cell to the strip")

    deltas = [(b[k] - a[k]) * 1e3 for k in ORDER]
    keep = sorted([(k, d) for k, d in zip(ORDER, deltas) if abs(d) > 0.4],
                  key=lambda kd: kd[1])
    ax2.barh([k for k, _ in keep], [d for _, d in keep],
             color=[COLOURS[ORDER.index(k)] for k, _ in keep], height=0.6)
    for i, (k, d) in enumerate(keep):
        ax2.text(d + 3, i, f"{d:.0f} mV", va="center", fontsize=7.5)
    ax2.set_xlabel("extra drop, 25 → 80 °C (mV)")
    ax2.grid(True, axis="x")
    ax2.set_xlim(0, max(deltas) * 1.25)
    ax2.set_title("What the 80 °C ambient actually costs")
    fig.legend(handles, labels, loc="lower center", ncol=7, fontsize=7.5,
               bbox_to_anchor=(0.5, -0.06))
    fig.tight_layout()
    fig.savefig(RESULTS / "fig7_sag_breakdown.png", bbox_inches="tight")
    print(f"\nwrote {RESULTS/'fig7_sag_breakdown.png'}")
    print("\nnot modelled: copper self-heating.  IPC-2221 puts RS2 at ~3 K rise and "
          "RS1 at ~6 K\nat 1.6 A, which is under 1 mOhm on each and about 1 mV at J5.")


if __name__ == "__main__":
    main()
