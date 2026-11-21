"""Bracket the VCC-copper assumption at 2 A / 50 C.

Three variants of the same operating point, differing only in Rvcc:

    full      PCB copper + J5 contact + pigtail   (the deck's default)
    pcb       82.2 mOhm of PCB copper only
    distributed  PCB copper / 3 (pixels tapped along the rail) + connectors
"""
import csv
import re
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "marajoara_v3_power"
BASE = (OUT / "cases" / "A_2000mA_50C.cir").read_text(encoding="ascii")
LTSPICE = Path.home() / "AppData/Local/Programs/ADI/Ltspice/LTspice.exe"

PCB = 0.0822 * (1 + 0.00393 * 30)     # 50 C
CONN = 0.040

variants = {
    "full": PCB + CONN,
    "pcb": PCB,
    "distributed": PCB / 3 + CONN,
}

rows = []
for name, r in variants.items():
    deck = re.sub(r"^Rvcc VCC NLOAD .*$", f"Rvcc VCC NLOAD {r:.6f}", BASE, flags=re.M)
    path = OUT / "cases" / f"A_2000mA_50C_{name}.cir"
    path.write_text(deck, encoding="ascii")
    subprocess.run([str(LTSPICE), "-b", path.name], cwd=path.parent, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    log = path.with_suffix(".log").read_text(encoding="utf-8", errors="replace")
    m = {k: float(v) for k, v in re.findall(r"^(\w+):\s+.*=\s*([-+\d.eE]+)", log, re.M)}
    eta = 100 * m["pload"] / (4.2 * m["icell"])
    rows.append((name, r, m["vload"], m["pvcc"], eta))
    print(f"{name:12} Rvcc={r*1e3:6.1f} mOhm  V(J5)={m['vload']:.3f} V  "
          f"Pvcc={m['pvcc']*1e3:5.0f} mW  eta={eta:.1f} %")

# the numbers live in the CSV; do not leave variant decks among the 60 cases
for name in variants:
    for ext in (".cir", ".log", ".raw", ".op.raw"):
        (OUT / "cases" / f"A_2000mA_50C_{name}{ext}").unlink(missing_ok=True)

with (OUT / "results" / "vcc_bracket.csv").open("w", newline="", encoding="utf-8") as fh:
    w = csv.writer(fh)
    w.writerow(["variant", "rvcc_ohm", "v_j5", "pvcc_w", "eta_cell_pct"])
    w.writerows(rows)
