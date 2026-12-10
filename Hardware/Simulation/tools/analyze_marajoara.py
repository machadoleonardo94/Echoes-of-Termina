"""Turn the Marajoara V3 case logs into one CSV and a set of summary tables.

Reads ``Hardware/Simulation/marajoara_v3_power/cases/*.log`` (LTspice ``.meas`` output) and
writes ``results/matrix.csv`` plus ``results/summary.md``.

Efficiency is reported two ways, because both are asked for in the brief:

    eta_cell  = P_load / (4.2 V * I_cell)     the ideal-EMF number
    eta_term  = P_load / (V_cell_term * I)    the cell-terminal number

Use ``eta_cell`` to compare against the PMOS study (its "source efficiency"),
``eta_term`` to compare against the board (its "circuit efficiency").

Usage:
    python Hardware/Simulation/tools/analyze_marajoara.py
"""
from __future__ import annotations

import csv
import json
import re
import statistics
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power"
CASES = OUT / "cases"
RESULTS = OUT / "results"
VBATT = 4.2
RTH_JA = 125.0        # AO3401A SOT-23, 1 in^2 2 oz Cu (model comment)
RTH_D1 = 45.0         # SS34 in D_SMC (05F study)

LINE = re.compile(r"^(?P<k>[a-z0-9_]+):\s+.*=\s*(?P<v>[-+0-9.eE]+)\s*(?:at|$)")
CASE = re.compile(r"^(?P<sim>[RAB])_(?P<ma>\d{4})mA_(?P<t>\d+)C$")


def parse_log(path: Path) -> dict[str, float]:
    vals: dict[str, float] = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = LINE.match(line.strip())
        if m:
            try:
                vals[m.group("k")] = float(m.group("v"))
            except ValueError:
                pass
    return vals


def row_for(path: Path) -> dict | None:
    m = CASE.match(path.stem)
    if not m:
        return None
    v = parse_log(path)
    if "vload" not in v or "icell" not in v:
        return None
    sim, load_ma, temp = m.group("sim"), int(m.group("ma")), int(m.group("t"))
    load = load_ma / 1000.0
    i_cell = v["icell"]
    d = dict(sim=sim, load=load, temp=temp)

    # voltages
    for k in ("vcell", "vbatt_term", "vbatt_pcb", "vq1s", "vq1d", "vmid",
              "vmid2", "vvcc", "vload", "vstrip", "vusb", "vgs34", "vgs1",
              "vampl", "vampr"):
        if k in v:
            d[k] = round(v[k], 5)

    d["icell"] = round(i_cell, 5)
    d["iload"] = round(v.get("iload", 0.0), 5)
    d["id1"] = round(v.get("id1", 0.0), 6)

    if sim == "R":
        d["pq1"] = round((v["vbatt_pcb"] - v["vq1s"]) * i_cell, 5)
        d["pq3"] = round((v["vq1s"] - v["vmid"]) * i_cell, 5)
        d["pq4"] = round((v["vmid"] - v["vload"]) * i_cell, 5)
        d["pfuse"] = d["pbt"] = d["pven"] = d["pmid"] = 0.0
        d["pvcc"] = 0.0
        d["pload"] = round(v["pload"], 5)
    else:
        for k in ("pq1", "pq3", "pq4", "pfuse", "pbt", "pven", "pmid",
                  "pbleed", "pr4", "pload", "pvcc", "pvcc_led", "pstrip",
                  "pfeedl", "pfeedr", "pampl", "pampr", "pcoill", "pcoilr",
                  "poutl", "poutr"):
            if k in v:
                d[k] = round(v[k], 5)

    p_fets = sum(d.get(k, 0.0) for k in ("pq1", "pq3", "pq4"))
    p_copper = sum(d.get(k, 0.0) for k in ("pfuse", "pbt", "pven", "pmid")) \
        + d.get("pvcc_led", d.get("pvcc", 0.0))
    d["p_fets"] = round(p_fets, 5)
    d["p_copper"] = round(p_copper, 5)
    d["p_cell"] = round(VBATT * i_cell, 5)
    d["p_term"] = round(v.get("vcell", v.get("vbatt_pcb", VBATT)) * i_cell, 5)

    if sim == "B":
        p_coil = d.get("pcoill", 0.0) + d.get("pcoilr", 0.0)
        # PoutL/PoutR are the output-copper losses (I^2 * 2 Rout), not the power
        # delivered: the coil measure is already separate.
        p_outtrace = d.get("poutl", 0.0) + d.get("poutr", 0.0)
        d["p_coil"] = round(p_coil, 5)
        d["p_speaker_trace"] = round(p_outtrace, 5)
        d["p_amp_loss"] = round(d.get("pampl", 0.0) + d.get("pampr", 0.0)
                                - p_outtrace - p_coil, 5)
        d["iload"] = round(i_cell, 5)
        d["p_useful"] = round(d.get("pstrip", 0.0) + p_coil, 5)
        d["eta_cell"] = round(100 * d["p_useful"] / d["p_cell"], 2) if i_cell else 0.0
        d["eta_term"] = round(100 * d["p_useful"] / d["p_term"], 2) if i_cell else 0.0
    else:
        d["eta_cell"] = round(100 * d["pload"] / d["p_cell"], 2) if i_cell else 0.0
        d["eta_term"] = round(100 * d["pload"] / d["p_term"], 2) if i_cell else 0.0

    # first-order junctions
    d["tj_q1"] = round(temp + RTH_JA * d.get("pq1", 0.0), 1)
    d["tj_q3"] = round(temp + RTH_JA * d.get("pq3", 0.0), 1)
    d["tj_q4"] = round(temp + RTH_JA * d.get("pq4", 0.0), 1)
    d["tj_max"] = max(d["tj_q1"], d["tj_q3"], d["tj_q4"])
    return d


def main() -> None:
    RESULTS.mkdir(parents=True, exist_ok=True)
    rows = [r for r in (row_for(p) for p in sorted(CASES.glob("*.log"))) if r]
    if not rows:
        raise SystemExit("no logs parsed - run gen_marajoara_cases.py --run first")

    keys = ["sim", "load", "temp", "icell", "iload", "vvcc", "vload", "vusb",
            "vgs34", "pq1", "pq3", "pq4", "p_fets", "pfuse", "pbt", "pven",
            "pmid", "pvcc", "pvcc_led", "p_copper", "pbleed", "p_cell",
            "p_term", "pload", "pstrip", "pfeedl", "pfeedr", "pcoill",
            "pcoilr", "p_coil", "p_speaker_trace", "p_amp_loss", "p_useful", "eta_cell",
            "eta_term", "tj_q1", "tj_q3", "tj_q4", "tj_max", "id1",
            "vampl", "vampr", "vstrip", "vbatt_pcb", "vq1s", "vmid"]
    keys = [k for k in keys if any(k in r for r in rows)]
    with (RESULTS / "matrix.csv").open("w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=keys, extrasaction="ignore")
        w.writeheader()
        for r in sorted(rows, key=lambda x: (x["sim"], x["temp"], x["load"])):
            w.writerow(r)
    (RESULTS / "matrix.json").write_text(json.dumps(rows, indent=1), encoding="utf-8")

    # ---------------------------------------------------------------- summary
    def pick(sim: str) -> list[dict]:
        return [r for r in rows if r["sim"] == sim]

    temps = sorted({r["temp"] for r in rows})
    loads = sorted({r["load"] for r in rows})
    lines = ["# Marajoara V3 power path - simulation matrix", ""]
    lines.append(f"{len(rows)} operating points: sims "
                 f"{sorted({r['sim'] for r in rows})}, "
                 f"loads {loads} A, ambients {temps} C")
    lines.append("")
    for sim, title in (("A", "SIM A - board power path (470 ohm bleed, fuse, copper)"),
                       ("B", "SIM B - A with the speaker branches"),
                       ("R", "SIM R - the reference 05F deck (1 k bleed, no copper)")):
        rs = pick(sim)
        if not rs:
            continue
        lines.append(f"## {title}")
        lines.append("")
        lines.append("V(VCC) at the far end of the rail, volts")
        lines.append("")
        lines.append("| load | " + " | ".join(f"{t} C" for t in temps) + " |")
        lines.append("|---:|" + "---:|" * len(temps))
        for ld in loads:
            cells = []
            for t in temps:
                m = [r for r in rs if r["load"] == ld and r["temp"] == t]
                cells.append(f"{m[0].get('vload', 0):.2f}" if m else "-")
            lines.append(f"| {ld:g} A | " + " | ".join(cells) + " |")
        lines.append("")
        lines.append("Efficiency, cell EMF to load (%)")
        lines.append("")
        lines.append("| load | " + " | ".join(f"{t} C" for t in temps) + " |")
        lines.append("|---:|" + "---:|" * len(temps))
        for ld in loads:
            cells = []
            for t in temps:
                m = [r for r in rs if r["load"] == ld and r["temp"] == t]
                cells.append(f"{m[0]['eta_cell']:.1f}" if m else "-")
            lines.append(f"| {ld:g} A | " + " | ".join(cells) + " |")
        lines.append("")
        lines.append("Q4 junction, first order (C)")
        lines.append("")
        lines.append("| load | " + " | ".join(f"{t} C" for t in temps) + " |")
        lines.append("|---:|" + "---:|" * len(temps))
        for ld in loads:
            cells = []
            for t in temps:
                m = [r for r in rs if r["load"] == ld and r["temp"] == t]
                cells.append(f"{m[0]['tj_q4']:.0f}" if m else "-")
            lines.append(f"| {ld:g} A | " + " | ".join(cells) + " |")
        lines.append("")
    (RESULTS / "summary.md").write_text("\n".join(lines), encoding="utf-8")
    print(f"wrote {RESULTS/'matrix.csv'} ({len(rows)} rows)")
    print("\n".join(lines[:40]))


if __name__ == "__main__":
    main()
