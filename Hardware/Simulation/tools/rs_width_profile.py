"""Width-integrated resistance of RS1 / RS2 / RS3 on the current layout.

A single nominal width applied to a straight-line length is not what the copper
does: every run mixes widths.  R is the sum over segments,

    R = sum_i  rho(T) * L_i / (w_i * t)

and this reports, per leg, how much length sits at each width, the resulting R,
the equivalent single width that would give the same R, and how that compares
with the one-width estimate.

RS1 spans two nets (the fuse is the boundary), and RS3 spans two copper islands
(U4 is on the left one, C25 on the right, joined only through the DF13 harness).

Usage:
    python Hardware/Simulation/tools/rs_width_profile.py
"""
from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(Path(__file__).resolve().parent))

from pcb_power_traces import (Board, PCB, r_of, RHO_CU_20C, ALPHA_CU,  # noqa: E402
                              COPPER_T)


def measure(board: Board, net: int, pa, pb, title: str) -> dict | None:
    res = board.shortest_path(net, pa, pb)
    print(f"\n{title}")
    if res is None:
        print("   -- no copper path between those pads in this net --")
        return None
    length, _layers, _n, path = res
    profile: dict[float, float] = {}
    for p in path:
        profile[p[3]] = profile.get(p[3], 0.0) + p[4]
    r25 = sum(r_of(p[4], p[3], 25) for p in path)
    r80 = sum(r_of(p[4], p[3], 80) for p in path)
    w_eq = (RHO_CU_20C * (1 + ALPHA_CU * 5) * length * 1e-3
            / (r25 * COPPER_T * 1e-3)) if r25 else 0.0
    print(f"   routed {length:7.2f} mm   R(25 C) = {r25*1e3:6.2f} mOhm   "
          f"R(80 C) = {r80*1e3:6.2f} mOhm")
    print("   width profile:  " + "   ".join(
        f"{w:g} mm x {L:5.1f} mm" for w, L in sorted(profile.items()) if w))
    print(f"   equivalent width {w_eq:.2f} mm")
    return {"length_mm": length, "profile": profile, "r25": r25, "r80": r80,
            "w_eq": w_eq}


def main() -> None:
    board = Board(PCB)
    print(f"layout: {PCB.name}   {len(board.segments)} tracks, {len(board.vias)} vias")
    print(f"        saved {PCB.stat().st_mtime:.0f}")

    a = measure(board, 13, ("BATT1", "1"), ("F1", "2"),
                "RS1a BATT1.1 -> F1.2   (connector to fuse)")
    b = measure(board, 3, ("F1", "1"), ("Q1", "2"),
                "RS1b F1.1 -> Q1.2      (fuse to the latch FET)")
    rs2 = measure(board, 50, ("D1", "1"), ("J5", "1"),
                  "RS2  D1.1 -> J5.1      (LED rail)")
    c = measure(board, 50, ("U4", "7"), ("TOP1", "3"),
                "RS3a U4.7 -> TOP1.3    (left island, to the harness)")
    d = measure(board, 50, ("MID1", "3"), ("C25", "1"),
                "RS3b MID1.3 -> C25.1   (right island, from the harness)")

    print("\n" + "=" * 72)
    if a and b:
        print(f"RS1  {(a['r25']+b['r25'])*1e3:6.2f} mOhm copper + 100 mOhm fuse "
              f"= {(a['r25']+b['r25'])*1e3+100:6.2f} mOhm at 25 C")
        print(f"     80 C: {(a['r80']+b['r80'])*1e3:6.2f} + "
              f"{100*(1+0.012*55):.0f} = "
              f"{(a['r80']+b['r80'])*1e3+100*(1+0.012*55):6.2f} mOhm")
    if rs2:
        print(f"RS2  {rs2['r25']*1e3:6.2f} mOhm at 25 C   "
              f"{rs2['r80']*1e3:6.2f} mOhm at 80 C")
    if c and d:
        print(f"RS3  {(c['r25']+d['r25'])*1e3:6.2f} mOhm on-board at 25 C  "
              f"({c['length_mm']+d['length_mm']:.0f} mm) + 2 DF13 contacts "
              f"+ the port board's VCC trace")
        print(f"     {(c['r80']+d['r80'])*1e3:6.2f} mOhm at 80 C")

    print("\none-width estimate vs measured, at 25 C")
    for name, L, w, meas in (
            ("RS1", a["length_mm"] + b["length_mm"] if a and b else 0, 0.80,
             (a["r25"] + b["r25"]) if a and b else 0),
            ("RS2", rs2["length_mm"] if rs2 else 0, 0.65, rs2["r25"] if rs2 else 0)):
        est = r_of(L, w, 25)
        print(f"   {name}: {L:6.2f} mm @ {w:g} mm -> {est*1e3:6.2f} mOhm   "
              f"measured {meas*1e3:6.2f}   ratio {meas/est:.2f}")


if __name__ == "__main__":
    main()
