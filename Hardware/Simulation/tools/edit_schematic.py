"""Apply the two fixes to the LTspice schematic.

1. the two current sinks carried the same `.param Iload=2`, so both asked for
   2 A; they now carry I1 = 1.3 A and I2 = 0.3 A on their own nodes
2. sixteen `.meas` lines still read `V(Load)`, which is only Rfb's far pad;
   they now read the node the load is actually on (`Rail_SNS`)

Pure text edits - no symbol moves, no wires.  A copy of the original is kept as
`*.asc.bak`.

Usage:
    python Hardware/Simulation/tools/edit_schematic.py            # dry run
    python Hardware/Simulation/tools/edit_schematic.py --write
"""
from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
ASC = (ROOT / "Hardware" / "Simulation" / "LTSPice_PMOS_losses"
       / "Performance_degradation_over_load_and_temperature.asc")
ENC = "cp1252"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()

    text = ASC.read_text(encoding=ENC, errors="replace")
    before = text
    changes = []

    # -- 1. the two loads --------------------------------------------------
    for old, new in (
        ("SYMATTR Value I=IloadUV(V(LED_strip))*loaden1(time)",
         "SYMATTR Value I=I1*0.5*(1+tanh((V(LED_strip)-2.7)/0.1))*loaden1(time)"),
        ("SYMATTR Value I=IloadUV(V(Pixel28))*loaden1(time)",
         "SYMATTR Value I=I2*0.5*(1+tanh((V(Pixel28)-2.7)/0.1))*loaden1(time)"),
    ):
        if old not in text:
            sys.exit(f"not found: {old}")
        text = text.replace(old, new)
        changes.append(old.split("Value ")[1])

    # -- 2. the stale load node -------------------------------------------
    n = text.count("V(Load)")
    if n != 16:
        sys.exit(f"expected 16 V(Load) references, found {n}")
    text = text.replace("V(Load)", "V(Rail_SNS)")
    changes.append(f"16 x V(Load) -> V(Rail_SNS)")

    # -- 3. parameters and the retired function ----------------------------
    old = "TEXT -1216 0 Left 2 !.param Iload=2"
    if old not in text:
        sys.exit("Iload param line not found")
    text = text.replace(old, "TEXT -1216 0 Left 2 !.param I1=1.3")

    old = "TEXT -1216 144 Left 2 !.func IloadUV(x) Iload*0.5*(1+tanh((x-2.7)/0.1))"
    if old in text:
        text = text.replace(
            old,
            "TEXT -1216 144 Left 2 ;IloadUV retired: each sink now carries I1 / I2")

    # -- 4. three measures worth having ------------------------------------
    extra = [
        "TEXT -1216 1520 Left 2 !.param I2=0.3",
        "TEXT -1216 1536 Left 2 !.meas tran Vstrip_31 FIND V(LED_strip) AT=31m",
        "TEXT -1216 1552 Left 2 !.meas tran Vpixel_31 FIND V(Pixel28) AT=31m",
        "TEXT -1216 1568 Left 2 !.meas tran Ibatt_tot_31 FIND -I(V1)-I(V3) AT=31m",
    ]
    anchor = "TEXT -1216 1504 Left 2 !.meas tran Vgs_56 FIND V(VUSB)-V(MID1) AT=56m"
    if anchor not in text:
        sys.exit("measure block anchor not found")
    text = text.replace(anchor, anchor + "\n" + "\n".join(extra))
    changes.append("added I2, Vstrip_31, Vpixel_31, Ibatt_tot_31")

    print(f"{ASC.name}: {len(changes)} edits")
    for c in changes:
        print("  -", c)
    if not args.write:
        print("\ndry run; pass --write to apply")
        return

    shutil.copy2(ASC, ASC.with_suffix(".asc.bak"))
    ASC.write_text(text, encoding=ENC, newline="\n")
    print(f"\nwritten (backup: {ASC.with_suffix('.asc.bak').name})")


if __name__ == "__main__":
    main()
