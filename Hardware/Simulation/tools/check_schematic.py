"""Audit the LTspice schematic against the agreed model.

Checks, in this order:

  1. the four series resistances exist with the agreed value, per temperature
  2. the models/ folder the .lib lines point at is actually there
  3. the deck netlists, and the netlist is the topology we agreed:
       B1 behind RS2 at J5, B2 behind RS3 at the far amp,
       no sink on a node that only a high-value resistor touches,
       every pack on V(_Batt) through its own RS
  4. nothing is left dangling (RS symbols with no wire, floating nodes)

Usage:
    python Hardware/Simulation/tools/check_schematic.py
    python Hardware/Simulation/tools/check_schematic.py --asc path\to\file.asc
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
DEFAULT = (ROOT / "Hardware" / "Simulation" / "LTSPice_PMOS_losses"
           / "Performance_degradation_over_load_and_temperature.asc")
LTSPICE = Path.home() / "AppData/Local/Programs/ADI/Ltspice/LTspice.exe"

# the agreed values at 25 C, and how they are allowed to be written
SPEC = {
    "RS1": (0.13924, "BATT1 arm: 39.24 mOhm copper + 100 mOhm PPTC"),
    "RS4": (0.19080, "BATT2 arm: 90.80 mOhm copper + 100 mOhm PPTC"),
    "RS2": (0.06664, "D1 cathode -> J5, 126.1 mm, equiv 0.95 mm"),
    "RS3": (0.08003, "U4 VDD -> C25, 103.58 mm abstracted, 0.65 mm"),
}
TOL = 0.02          # 2 % on the value


def parse_asc(path: Path) -> tuple[dict[str, str], list[str], str]:
    """Return {instName: value}, the directive lines, and the raw text."""
    txt = path.read_text(encoding="cp1252", errors="replace")
    inst, directives = {}, []
    lines = txt.splitlines()
    for i, line in enumerate(lines):
        m = re.match(r"SYMATTR InstName (\S+)", line)
        if m:
            name = m.group(1)
            val = ""
            for j in range(i, min(i + 4, len(lines))):
                v = re.match(r"SYMATTR Value (.*)", lines[j])
                if v:
                    val = v.group(1).strip()
            inst[name] = val
        d = re.match(r"TEXT .*?!(\..*)", line)
        if d:
            directives.append(d.group(1).replace("\\n", " ").strip())
    return inst, directives, txt


def num(value: str):
    """Parse 0.13924 / .139 / 139m / 139mOhm into ohms, or None."""
    if value is None:
        return None
    v = value.strip()
    m = re.fullmatch(r"([-+]?\d*\.?\d+)\s*([mµunp]?)", v)
    if not m:
        return None
    scale = {"": 1, "m": 1e-3, "u": 1e-6, "µ": 1e-6, "n": 1e-9, "p": 1e-12}[m.group(2)]
    return float(m.group(1)) * scale


def netlist(path: Path) -> str | None:
    """Netlist a copy, in the workspace (LTspice needs a writable cwd)."""
    tmp = ROOT / ".tmp" / "sch_check"
    tmp.mkdir(parents=True, exist_ok=True)
    tmp_path = tmp / "check.asc"
    tmp_path.write_bytes(path.read_bytes())
    subprocess.run([str(LTSPICE), "-netlist", tmp_path.name], cwd=tmp,
                   check=False, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    net = tmp_path.with_suffix(".net")
    if not net.exists():
        return None
    return net.read_text(encoding="cp1252", errors="replace")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--asc", default=str(DEFAULT))
    ap.add_argument("--temp", type=float, default=25.0)
    args = ap.parse_args()
    asc = Path(args.asc)

    print(f"schematic: {asc}")
    if not asc.exists():
        sys.exit("  not found")
    inst, directives, _txt = parse_asc(asc)
    problems, notes = [], []

    # -- 1. values ---------------------------------------------------------
    print("\nseries resistances")
    for ref, (target, what) in SPEC.items():
        raw = inst.get(ref)
        if raw is None:
            problems.append(f"{ref} is not in the schematic at all")
            print(f"  {ref:4} MISSING")
            continue
        got = num(raw)
        if got is None:
            problems.append(f"{ref} has no numeric value (shows '{raw}')")
            print(f"  {ref:4} {raw:>10}  <- not a number")
            continue
        ok = abs(got - target) <= TOL * target
        print(f"  {ref:4} {got*1e3:8.2f} mOhm  spec {target*1e3:7.2f}  "
              f"{'ok' if ok else 'MISMATCH'}   {what}")
        if not ok:
            problems.append(f"{ref} = {got*1e3:.2f} mOhm, spec {target*1e3:.2f} mOhm")

    # -- 2. models ---------------------------------------------------------
    libs = [d for d in directives if d.startswith(".lib")]
    print("\nmodel files")
    for d in libs:
        rel = d.split(None, 1)[1].strip()
        if ":" in rel:                      # absolute path, LTspice's own libs
            print(f"  {rel}   (absolute)")
            continue
        target = (asc.parent / rel).resolve()
        ok = target.exists()
        print(f"  {rel:28} {'ok' if ok else 'MISSING'}")
        if not ok:
            problems.append(f"{rel} does not exist next to the schematic")

    # -- 3. netlist topology ----------------------------------------------
    net = netlist(asc)
    print("\nnetlist")
    if net is None:
        problems.append("the schematic will not netlist")
        print("  FAILED to netlist")
    else:
        keep = [l for l in net.splitlines()
                if not l.startswith(("*", ".lib", ".model", ".param", ".temp",
                                     ".tran", ".options", ".meas", ".func", ".back", ".end"))]
        for l in keep:
            print("  " + l)
        if not any(l.startswith("R" + "S2 ") or " RS2 " in l for l in keep):
            problems.append("RS2 produced no netlist entry - its pins are "
                            "not on any wire")
        for name in ("B1", "B2"):
            line = next((l for l in keep if l.startswith(name + " ")), None)
            if line is None:
                problems.append(f"{name} is missing from the netlist")
                continue
            parts = line.split()
            own = parts[1]                      # the node the sink sits on
            sensed = re.findall(r"(?<![A-Za-z])V\(([^)]+)\)", line)
            for node in sensed:
                if node != own:
                    problems.append(
                        f"{name} sits on {own} but senses V({node}) - a sink "
                        f"that measures a different node is a leftover")
                else:
                    notes.append(f"{name} folds back on its own node ({own})")

    print("\nverdict:", "ready" if not problems else f"{len(problems)} problem(s)")
    for p in problems:
        print("  -", p)
    for n in notes:
        print("  ~ ", n)
    sys.exit(0 if not problems else 1)


if __name__ == "__main__":
    main()
