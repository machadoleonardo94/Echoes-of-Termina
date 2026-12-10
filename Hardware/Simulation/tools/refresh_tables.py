"""Rebuild the report's sweep tables from the CSV files.

§7, §8 and the two §9 comparison tables are derived numbers; when a deck changes
they must change with it.  This finds each table by its header line and rewrites
the rows underneath, so the document cannot drift from the results.

Usage:
    python Hardware/Simulation/tools/refresh_tables.py
"""
from __future__ import annotations

import csv
import io
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power"
RESULTS = OUT / "results"
README = OUT / "README.md"

NORMAL_1 = RESULTS / "corrected_sweep.csv"
NORMAL_2 = RESULTS / "sweep_corrected_2packs.csv"
STRESS_1 = RESULTS / "sweep_stress_3.7V_1300+800mA.csv"
STRESS_2 = RESULTS / "sweep_stress_3.7V_1300+800mA_2packs.csv"


def load(path: Path) -> list[dict]:
    with path.open(encoding="utf-8") as fh:
        return [{k: float(v) for k, v in r.items()} for r in csv.DictReader(fh)]


def replace_table(text: str, header: str, rows: list[str],
                  occurrence: int = 0) -> str:
    """Swap the body of the markdown table whose header starts with `header`."""
    lines = text.splitlines()
    hits = [i for i, l in enumerate(lines) if l.strip() == header]
    if len(hits) <= occurrence:
        raise SystemExit(f"table not found: {header}")
    i = hits[occurrence]
    # header, then the |---| separator, then rows
    j = i + 1
    if j >= len(lines) or not lines[j].lstrip().startswith("|"):
        raise SystemExit(f"no separator after: {header}")
    j += 1
    end = j
    while end < len(lines) and lines[end].lstrip().startswith("|"):
        end += 1
    return "\n".join(lines[:j] + rows + lines[end:])


def fmt(x: float, nd: int = 0) -> str:
    return f"{x:.{nd}f}"


def main() -> None:
    n1, n2 = load(NORMAL_1), load(NORMAL_2)
    s1, s2 = load(STRESS_1), load(STRESS_2)
    text = README.read_text(encoding="utf-8")

    # --- §7: one pack, normal --------------------------------------------
    rows = [
        f"| {r['temp']:.0f} °C | {r['vvcc31']:.3f} | {r['vload1_31']:.3f} | "
        f"{r['vload2_31']:.3f} | {r['eta31']:.1f} % | {r['prs1']*1e3:.0f} | "
        f"{r['pq1']*1e3:.0f} | {r['pq3']*1e3:.0f} | {r['pq4']*1e3:.0f} | "
        f"{r['prs2']*1e3:.0f} | {r['prs3']*1e3:.1f} | {r['tj_q4']:.0f} °C |"
        for r in n1]
    text = replace_table(
        text, "| Tamb | VCC | @J5 | @U5 | η | RS1 | Q1 | Q3 | Q4 | RS2 | RS3 | Tj Q4 |", rows)

    # --- §8: one pack, stress --------------------------------------------
    rows = [
        f"| {r['temp']:.0f} °C | {r['icell31']*1e3:.0f} mA | {r['vvcc31']:.3f} | "
        f"**{r['vload1_31']:.3f}** | {r['vload2_31']:.3f} | {r['eta31']:.1f} % | "
        f"{r['prs1']*1e3:.0f} | {r['pq1']*1e3:.0f} | {r['pq3']*1e3:.0f} | "
        f"{r['pq4']*1e3:.0f} | {r['prs2']*1e3:.0f} | {r['prs3']*1e3:.1f} | "
        f"{r['tj_q4']:.0f} °C |"
        for r in s1]
    text = replace_table(
        text,
        "| Tamb | I cell | VCC | **@J5** | @U5 | η | RS1 | Q1 | Q3 | Q4 | RS2 | RS3 | Tj Q4 |",
        rows)

    # --- §9: the two comparisons -----------------------------------------
    header = "| Tamb | V(J5) one pack | two packs | Δ | η one | η two | Tj Q4 one | two |"
    for occurrence, (a, b) in enumerate(((n1, n2), (s1, s2))):
        rows = [
            f"| {x['temp']:.0f} °C | {x['vload1_31']:.3f} | **{y['vload1_31']:.3f}** | "
            f"+{(y['vload1_31']-x['vload1_31'])*1e3:.0f} mV | {x['eta31']:.1f} % | "
            f"{y['eta31']:.1f} % | {x['tj_q4']:.0f} °C | {y['tj_q4']:.0f} °C |"
            for x, y in zip(a, b)]
        text = replace_table(text, header, rows, occurrence)

    README.write_text(text, encoding="utf-8", newline="\n")
    print("refreshed 4 tables from the sweeps")
    for label, rows in (("normal 1 pack", n1), ("normal 2 packs", n2),
                        ("stress 1 pack", s1), ("stress 2 packs", s2)):
        r = rows[0]
        print(f"  {label:16} 25 °C: V(J5) {r['vload1_31']:.3f} V  eta {r['eta31']:.2f} %")


if __name__ == "__main__":
    main()
