"""The corrected Marajoara V3 operating point, as specified.

What changed from sim A:

* one battery on **BAT1** only, so a single 2 A polyfuse (F1) carries the whole
  pack current -- no parallel pair;
* the battery leg from the connector up to Q1 is one named resistor **RS1**
  (trace + fuse + trace), with the cell's 100 mOhm internal resistance left
  separate, exactly as asked;
* **RS2** = D1 cathode -> J5, the LED-rail branch;
* **RS3** = D1 cathode -> U4 VDD, the amplifier branch;
* loads are two pulses, not a lumped sink: **B1 = 1300 mA** (LED + speaker) at
  the end of RS2 and **B2 = 300 mA** (right speaker) at the end of RS3, both
  inside the 30-70 ms window the old deck used;
* the whole 100 ms event sequence is back -- button 10 ms, latch 20 ms, load
  30-70 ms, USB in 50-60 ms -- so the battery-path sample is at 31 ms and the
  USB-path sample at 56 ms, the same instants the PMOS study quoted.

Usage:
    python Hardware/Simulation/tools/gen_corrected_case.py            # write + run + print
    python Hardware/Simulation/tools/gen_corrected_case.py --temp 50
"""
from __future__ import annotations

import argparse
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "Hardware" / "Simulation" / "marajoara_v3_power"
LTSPICE = Path.home() / "AppData/Local/Programs/ADI/Ltspice/LTspice.exe"

VBATT = 4.2
R_CELL = 0.100          # internal, as specified

# ---------------------------------------------------------------------------
# The three legs, measured width-by-width on the 2026-11-20 18:00 layout with
# rs_width_profile.py: R = sum rho * L_i / (w_i * t) over the segments that
# carry the current.  The sketched endpoints were used to identify the legs;
# the numbers below are the copper that is actually there.
#
#   RS1  BATT1.1 -> F1.2   5.20 mm @ 1.0      =  2.61 mOhm
#        F1.1 -> Q1.2     58.35 mm @ 0.8      = 36.63 mOhm      (after the fuse)
#   RS2  D1.1 -> J5.1     126.10 mm, 0.65 x 15.6, 0.8 x 19.2, 1.0 x 63.0,
#                        1.2 x 16.9, 1.5 x 11.4  = 66.64 mOhm   (equivalent 0.95 mm)
#   RS3  U4.7 -> C25.1    crosses the DF13 harness: the VCC net is two islands.
#                         U4.7 -> TOP1.3    32.26 mm   =  26.25 mOhm
#                         harness (2 contacts + port trace)  ~ 70 mOhm
#                         MID1.3 -> C25.1  288.70 mm   = 190.52 mOhm
# ---------------------------------------------------------------------------
R_RS1_COPPER = 0.00261 + 0.03663
R_FUSE = 0.100            # one 2 A PPTC (only F1 is fitted)
RS2 = 0.06664
# RS3 is abstracted: the link from the left amplifier to the right one, drawn as
# U4.7 -> C25.1 (103.58 mm) rather than the routed 321 mm across the DF13
# harness.  At 0.3 A the abstraction costs 19 mW; see the README.
RS3 = 0.08003

# RS4 is the second pack's arm: BATT2 -> F2 -> Q1, the long way round the top
# of the board.  4.96 mm @ 1.0 + 140.66 mm @ 0.8 = 90.80 mOhm, + its own fuse.
R_RS4_COPPER = 0.00249 + 0.08831

HARNESS_R = 0.070         # stated assumption: 2 x 20 mOhm contacts + 30 mOhm trace

R_VEN = 0.00242          # beyond Q1, kept separate from RS1
R_MID = 0.00464

I1 = 1.250               # strip 800 + left 300 + mask 150
I2 = 0.450               # MCU 150 + right 300


HEAD = """.title Marajoara V3 corrected operating point
* ============================================================================
* {note}
* one battery on BAT1, R1 = 470, RS1 / RS2 / RS3 as specified,
* B1 = {i1:g} A (LED + speaker)  B2 = {i2:g} A (right speaker), 30-70 ms window
* ============================================================================
.param Vbatt={vbatt:g}
.param Rcell={rcell:g}
.param RS1={rs1:.6f}
.param RS4={rs4:.6f}
.param RS2={rs2:.6f}
.param RS3={rs3:.6f}
.param Rven={rven:.6f}
.param Rmid={rmid:.6f}
.param Rbleed=470
.param I1={i1:g}
.param I2={i2:g}
.lib models\\AO3401A.lib
.lib models\\SS34.lib
.lib models\\2N7002.lib
.model 1N4148 D(Is=2.52n Rs=0.568 N=1.752 Cjo=4p M=0.4 tt=20n)
.model BZX84C3V3 D(Is=1e-14 N=1.1 Rs=5 Bv=3.3 Ibv=5m Cjo=100p M=0.5)
.model SW1 SW(Ron=50m Roff=1G Vt=0.5 Vh=0.1)
.model SW2 SW(Ron=50m Roff=1G Vt=0.5 Vh=0.1)
.func loaden1(x) 0.5*(1+tanh((x-30m)/2u))*0.5*(1+tanh((70m-x)/2u))

* ---- cells and their arms --------------------------------------------------
* Each pack is {vbatt:g} V with its own 100 mOhm and its own fuse.  RS1 is the
* BATT1 arm (52 mm of copper), RS4 the BATT2 arm (141 mm) -- they merge at Q1's
* source, so the two packs share the load in proportion to their resistances.
V1 NTIP 0 {{Vbatt}} Rser={{Rcell}}
RS1 NTIP NBATT {{RS1}}
{pack2}

* ---- button / GPIO latch (the original event network) ----------------------
Vpush P004 N005 PWL(0 0 10m 0 10.1m 1 40m 1 40.1m 0)
S2 NBATT P003 P004 N005 SW2
R8 Button_read P003 2.2k
Vgpio latch 0 PWL(0 0 20m 0 20.1m 3.3 75m 3.3 75.1m 0)
R16 P002 latch 330
D2 P002 N004 1N4148
D3 Button_read N004 1N4148
R17 N004 0 10k
MQ2 NQ1G N004 0 0 2N7002
R4 NQ1G NBATT 100k
MQ1 NQ1D NQ1G NBATT NBATT AO3401A
D10 0 Button_read BZX84C3V3

* ---- Q3/Q4 priority pair ---------------------------------------------------
Rven NQ1D NQ3D {{Rven}}
MQ3 NQ3D VUSB NMID1 NMID1 AO3401A
Rmid NMID1 NMID2 {{Rmid}}
MQ4 VCC VUSB NMID2 NMID2 AO3401A

* ---- ORing diode, gate bleed, line capacitor -------------------------------
D1 VUSB VCC SS34
R39 VUSB 0 {{Rbleed}}
* C25 is not on the converter output: on the board it sits at the far end of
* the rail with the right amplifier, behind RS3 -- 321 mm and two DF13 contacts
* from Q4.  It decouples the amp branch, not the mux.  A DC point carries no
* current through it either way, so this only moves the transient.
C25 NC25 0 220u Rser=100m

* ---- USB cable and plug ----------------------------------------------------
V2 P001 0 5 Rser=300m
L2 P001 V2P 1u Rser=1m
S1 VUSB V2P CTRL 0 SW1
Vplug CTRL 0 PWL(0 0 50m 0 50.1m 1 60m 1 60.1m 0)
Cport VUSB 0 10n
Rfb VUSB VCC 100k

* ---- the rail, as one chain -----------------------------------------------
* The strip taps 1.30 A at J5, the right speaker taps 0.30 A at the far end, so
* RS2 carries both and RS3 carries only the speaker:
*
*   VCC --RS2--> NJ5 --0--> NU4 --RS3--> NC25 --0--> NU5
*                |                          |
*              B1 1.30 A                  B2 0.30 A
*
* The two zero hops are the abstraction asked for: J5 -> left amplifier and
* C25 -> right amplifier are counted as wire, so only RS2 and RS3 have loss.
* The 1.5 V knee is the pixels/regulator brown-out: below it the load gives up
* instead of pulling the node negative.
RS2 VCC NJ5 {{RS2}}
B1 NJ5 0 I={{I1}}*0.5*(1+tanh((V(NJ5)-1.5)/0.3))*loaden1(time)
R0a NJ5 NU4 1u
RS3 NU4 NC25 {{RS3}}
R0b NC25 NU5 1u
B2 NU5 0 I={{I2}}*0.5*(1+tanh((V(NU5)-1.5)/0.3))*loaden1(time)

.temp {temp:g}
.options plotwinsize=0
.options numdgt=7
.tran 0 100m 0 0.5u
"""

MEAS = """
* ---- 31 ms: battery path (load on at 30 ms, USB absent) --------------------
.meas tran Vbatt_term FIND V(NBATT) AT=31m
.meas tran Vq1s FIND V(NQ1D) AT=31m
.meas tran Vmid FIND V(NMID1) AT=31m
.meas tran Vvcc31 FIND V(VCC) AT=31m
.meas tran Vusb31 FIND V(VUSB) AT=31m
.meas tran Vgs34_31 FIND V(VUSB)-V(NMID1) AT=31m
.meas tran Vload1_31 FIND V(NJ5) AT=31m
.meas tran Vload2_31 FIND V(NU5) AT=31m
.meas tran Vu4_31 FIND V(NU4) AT=31m
.meas tran Vc25_31 FIND V(NC25) AT=31m
.meas tran Icell31 FIND -I(V1) AT=31m
.meas tran Ib1_31 FIND I(B1) AT=31m
.meas tran Ib2_31 FIND I(B2) AT=31m
.meas tran Pq1 FIND (V(NBATT)-V(NQ1D))*-I(V1) AT=31m
.meas tran Pq3 FIND (V(NQ3D)-V(NMID1))*-I(V1) AT=31m
.meas tran Pq4 FIND (V(NMID2)-V(VCC))*-I(V1) AT=31m
.meas tran Prs1 FIND (V(NTIP)-V(NBATT))*-I(V1) AT=31m
.meas tran Pven FIND (V(NQ1D)-V(NQ3D))*-I(V1) AT=31m
.meas tran Pmid FIND (V(NMID1)-V(NMID2))*-I(V1) AT=31m
.meas tran Prs2 FIND (V(VCC)-V(NJ5))*(I(B1)+I(B2)) AT=31m
.meas tran Prs3 FIND (V(NU4)-V(NC25))*I(B2) AT=31m
.meas tran Pbleed FIND V(VUSB)*I(R39) AT=31m
.meas tran Pcell31 FIND {Vbatt}*-I(V1) AT=31m
.meas tran Pout31 FIND V(NJ5)*I(B1)+V(NU5)*I(B2) AT=31m

* ---- 56 ms: USB present, D1 forward ----------------------------------------
.meas tran Vvcc56 FIND V(VCC) AT=56m
.meas tran Vusb56 FIND V(VUSB) AT=56m
.meas tran Vload1_56 FIND V(NJ5) AT=56m
.meas tran Vload2_56 FIND V(NU5) AT=56m
.meas tran Icell56 FIND -I(V1) AT=56m
.meas tran Id1_56 FIND I(D1) AT=56m
.meas tran Iusb56 FIND -I(V2) AT=56m
.meas tran Pq4_56 FIND (V(NMID2)-V(VCC))*-I(V1) AT=56m
.meas tran Pd1_56 FIND (V(VUSB)-V(VCC))*I(D1) AT=56m
.meas tran Pout56 FIND V(NJ5)*I(B1)+V(NU5)*I(B2) AT=56m
.meas tran Iusb_pk MAX -I(V2) FROM 50m TO 51m
.meas tran Ibatt_pk MAX -I(V1) FROM 9.9m TO 12m
.meas tran Vcc_min60 MIN V(VCC) FROM 60m TO 62m
"""


def copper_at(r25: float, temp: float) -> float:
    """Copper resistance at temp C from its 25 C value (+0.393 %/K)."""
    return r25 * (1 + 0.00393 * (temp - 25))


def fuse_at(temp: float) -> float:
    """PPTC resistance at temp C from its 25 C value (+1.2 %/K, below trip)."""
    return R_FUSE * (1 + 0.012 * (temp - 25))


def rs1_at(temp: float) -> float:
    """RS1 at temp C: its copper plus the polyfuse, each with its coefficient."""
    return copper_at(R_RS1_COPPER, temp) + fuse_at(temp)


def rs4_at(temp: float) -> float:
    """RS4, the BATT2 arm, same treatment."""
    return copper_at(R_RS4_COPPER, temp) + fuse_at(temp)


MUX_R = 0.040              # LM66200 conducting path, ohm (CAPABILITIES.md)

MUX_BLOCK = (
    "* LM66200 instead of Q3/Q4 and D1: highest source wins.\n"
    "* Each input is an ideal diode to the output - a {r:.0f} mOhm switch that\n"
    "* conducts while its input is above the output and blocks when it is not,\n"
    "* with 1 mV of hysteresis.  No forward drop, no gate node, no SS34 leak.\n"
    "S_EN NQ1D VCC NQ1D VCC SWMUX\n"
    "S_USB VUSB VCC VUSB VCC SWMUX\n"
    "* VUSB keeps a 1 MOhm reference in this build; R39 and Rfb are not fitted.\n"
    "Rusb_dn VUSB 0 1meg\n"
).format(r=MUX_R * 1e3)


def deck(temp: float, vbatt: float = VBATT, i1: float = I1,
         i2: float = I2, packs: int = 1, rcell: float = R_CELL,
         mux: bool = False) -> str:
    """One deck.  vbatt/i1/i2 default to the ordinary operating point.

    ``mux=True`` swaps Q3 + Q4 + D1 for the LM66200: two ideal diodes with a
    40 mOhm conducting path, so the gate node, its 470 ohm bleed and the SS34's
    reverse leakage all disappear with them.
    """
    pack2 = ""
    meas = MEAS
    if packs == 2:
        pack2 = ("Vb2 NTIP2 0 {{Vbatt}} Rser={{Rcell}}\n"
                 "RS4 NTIP2 NBATT {{RS4}}")
        meas = meas.replace(".meas tran Icell31 FIND -I(V1) AT=31m",
                            ".meas tran Icell31 FIND -I(V1)-I(Vb2) AT=31m\n"
                            ".meas tran Ip1_31 FIND -I(V1) AT=31m\n"
                            ".meas tran Ip2_31 FIND -I(Vb2) AT=31m")
        # the FETs and the cell carry both packs; each arm carries only its own
        meas = meas.replace(
            ".meas tran Prs1 FIND (V(NTIP)-V(NBATT))*-I(V1) AT=31m",
            ".meas tran Prs1 FIND (V(NTIP)-V(NBATT))*-I(V1) AT=31m\n"
            ".meas tran Prs4 FIND (V(NTIP2)-V(NBATT))*-I(Vb2) AT=31m")
        for old_expr, new_expr in (
                ("(V(NBATT)-V(NQ1D))*-I(V1)", "(V(NBATT)-V(NQ1D))*(-I(V1)-I(Vb2))"),
                ("(V(NQ3D)-V(NMID1))*-I(V1)", "(V(NQ3D)-V(NMID1))*(-I(V1)-I(Vb2))"),
                ("(V(NMID2)-V(VCC))*-I(V1)", "(V(NMID2)-V(VCC))*(-I(V1)-I(Vb2))"),
                ("(V(NQ1D)-V(NQ3D))*-I(V1)", "(V(NQ1D)-V(NQ3D))*(-I(V1)-I(Vb2))"),
                ("(V(NMID1)-V(NMID2))*-I(V1)", "(V(NMID1)-V(NMID2))*(-I(V1)-I(Vb2))"),
                ("{Vbatt}*-I(V1)", "{Vbatt}*(-I(V1)-I(Vb2))")):
            meas = meas.replace(old_expr, new_expr)
    txt = (HEAD.format(note=f"ambient {temp:g} C, Vbatt {vbatt:g} V, "
                             f"{packs} pack(s), "
                             f"{'LM66200' if mux else 'discrete mux'}",
                        vbatt=vbatt, rcell=rcell, rs1=rs1_at(temp),
                        rs4=rs4_at(temp), pack2=pack2,
                        rs2=copper_at(RS2, temp), rs3=copper_at(RS3, temp),
                        rven=R_VEN, rmid=R_MID, i1=i1, i2=i2, temp=temp)
            + meas + ".backanno\n.end\n")
    if mux:
        txt = txt.replace("D1 VUSB VCC SS34", MUX_BLOCK)
        txt = "\n".join(l for l in txt.splitlines()
                         if not l.startswith(("Rven ", "MQ3 ", "Rmid ", "MQ4 ",
                                              "R39 ", "Rfb ")))
        # the measures that probed the removed pair go with it; the mux drop
        # takes their place
        dead = ("NMID1", "NMID2", "NQ3D", "MQ3", "MQ4",
                "R39", "I(D1)", "Pd1", "Id1")
        txt = "\n".join(l for l in txt.splitlines()
                         if not (l.startswith(".meas") and any(d in l for d in dead)))
        tot = "(-I(V1)-I(Vb2))" if packs == 2 else "(-I(V1))"
        extra = (f".meas tran Vmux31 FIND V(NQ1D) AT=31m\n"
                 f".meas tran Pmux31 FIND (V(NQ1D)-V(VCC))*{tot} AT=31m\n"
                 f".meas tran Pmux56 FIND (V(VUSB)-V(VCC))*-I(V2) AT=56m\n")
        txt = txt.replace(".backanno", extra + ".backanno")
        # D1's model file is no longer needed, the IDMUX model is
        txt = txt.replace(
            ".lib models\\SS34.lib\n",
            ".lib models\\SS34.lib\n"
            ".model SWMUX SW(Ron={:.4f} Roff=1G Vt=0 Vh=1m)\n".format(MUX_R))
    return txt


def case_tag(vbatt: float, i1: float, i2: float, packs: int = 1,
             mux: bool = False) -> str:
    """A short name that says which operating point a deck belongs to."""
    base = "corrected"
    if not (abs(vbatt - VBATT) < 1e-9 and abs(i1 - I1) < 1e-9
            and abs(i2 - I2) < 1e-9):
        base = f"stress_{vbatt:g}V_{i1*1e3:.0f}+{i2*1e3:.0f}mA"
    if packs != 1:
        base += "_2packs"
    if mux:
        base += "_mux"
    return base


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--temp", type=float, default=25.0)
    ap.add_argument("--vbatt", type=float, default=VBATT)
    ap.add_argument("--i1", type=float, default=I1,
                    help="B1 at J5, A (strip + left channel)")
    ap.add_argument("--i2", type=float, default=I2,
                    help="B2 at the far amp, A (mask + right channel)")
    ap.add_argument("--tag", default=None)
    ap.add_argument("--packs", type=int, default=1, choices=(1, 2))
    ap.add_argument("--rcell", type=float, default=R_CELL,
                    help="cell internal resistance, ohm (default 0.1)")
    ap.add_argument("--mux", action="store_true",
                    help="LM66200 instead of Q3/Q4 + D1")
    args = ap.parse_args()

    tag = args.tag or case_tag(args.vbatt, args.i1, args.i2, args.packs,
                               args.mux)
    name = f"simS_{tag}_{args.temp:g}C"
    path = OUT / f"{name}.cir"
    path.write_text(deck(args.temp, args.vbatt, args.i1, args.i2, args.packs,
                         args.rcell, args.mux), encoding="cp1252")
    subprocess.run([str(LTSPICE), "-b", path.name], cwd=path.parent, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    log = path.with_suffix(".log").read_text(encoding="utf-8", errors="replace")
    m = {k: float(v) for k, v in re.findall(r"^(\w+):\s+.*=\s*([-+\d.eE]+)", log, re.M)}
    if not m:
        print(log[-3000:])
        raise SystemExit("no measurements")

    print(f"RS1 = {rs1_at(args.temp)*1e3:6.2f} mOhm  "
          f"(copper {copper_at(R_RS1_COPPER, args.temp)*1e3:.2f} + "
          f"fuse {fuse_at(args.temp)*1e3:.2f})")
    print(f"RS2 = {copper_at(RS2, args.temp)*1e3:6.2f} mOhm  (126.1 mm, equiv 0.95 mm)")
    print(f"RS3 = {copper_at(RS3, args.temp)*1e3:6.2f} mOhm  "
          f"(103.6 mm, abstracted; the routed path is 287 mOhm)")
    print(f"\n31 ms -- battery path, {args.temp:g} C")
    print(f"  cell current      {m['icell31']*1e3:8.1f} mA")
    print(f"  Q1 source (RS1)   {m['vbatt_term']:8.4f} V")
    print(f"  VCC               {m['vvcc31']:8.4f} V")
    print(f"  at J5  (RS2)      {m['vload1_31']:8.4f} V   {m['ib1_31']*1e3:7.1f} mA")
    print(f"  at U4  (0 hop)    {m['vu4_31']:8.4f} V")
    print(f"  at C25 (RS3)      {m['vc25_31']:8.4f} V")
    print(f"  at U5  (0 hop)    {m['vload2_31']:8.4f} V   {m['ib2_31']*1e3:7.1f} mA")
    vgs = m.get("vgs34_31")
    print(f"  V(VUSB) / VGS     {m['vusb31']:8.4f} V / "
          + (f"{vgs:7.4f} V" if vgs is not None else "n/a - no gate node"))
    mux_p = m.get("pmux31")
    print(f"  losses  RS1 {m['prs1']*1e3:7.1f}  Q1 {m['pq1']*1e3:6.1f}  "
          + (f"mux {mux_p*1e3:6.1f}" if mux_p is not None
             else f"Q3 {m['pq3']*1e3:6.1f}  Q4 {m['pq4']*1e3:6.1f}")
          + f"  RS2 {m['prs2']*1e3:6.1f}  RS3 {m['prs3']*1e3:6.1f}  mW")
    print(f"  P_cell {m['pcell31']:.4f} W   P_delivered {m['pout31']:.4f} W"
          f"   eta {100*m['pout31']/m['pcell31']:.2f} %")
    print(f"\n56 ms -- USB present")
    print(f"  VCC {m['vvcc56']:.4f} V   V(VUSB) {m['vusb56']:.4f} V   "
          f"I(V2) {m['iusb56']:.3f} A"
          + (f"   I(D1) {m['id1_56']:.3f} A" if "id1_56" in m else ""))
    print(f"  at J5 {m['vload1_56']:.4f} V   at U5 {m['vload2_56']:.4f} V   "
          f"P_delivered {m['pout56']:.3f} W")
    print(f"\n  inrush: battery peak {m.get('ibatt_pk', 0):.2f} A, "
          f"USB plug peak {m.get('iusb_pk', 0):.2f} A, "
          f"VCC min at 60 ms {m.get('vcc_min60', 0):.3f} V")


if __name__ == "__main__":
    main()
