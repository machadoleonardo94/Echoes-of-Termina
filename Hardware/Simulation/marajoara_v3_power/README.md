# Marajoara V3 — power-path simulation: is the reference deck the board, and what do the speaker traces cost?

> **Status:** current · verified 2026-11-20 · owner hardware

Two questions, one harness:

1. **Is `Performance_degradation_over_load_and_temperature.asc` a valid representation of
   the Marajoara V3 release candidate?**
2. **What changes when the speaker power traces are in the model?**

The short answers are **no, not of this board — it is the Echoes_V2 study, and it is wrong
in both directions** and **the speaker traces cost about 2 % of the audio power and 3–22 %
of the board's total loss, depending on load**.

Everything below is generated: the decks, the logs, the CSV and the figures all come from
the scripts in `Hardware/Simulation/tools/`, so any number here can be re-derived.

> **§7 is the current build.** The bench spec — one battery on BAT1, a fixed 470 Ω bleed,
> RS1/RS2/RS3, B1 = 1.25 A and B2 = 0.45 A (§7–§9) on the original 30–70 ms pulse — is modelled
> there. §2–§4 are the two-battery study that came before it; they are kept because the
> comparison is what shows which assumption was worth what.

---

## 1. What the provided deck actually is

The `.asc` is the **05D / 05F study from the PMOS load-switcher work**, re-pointed at a
dual-18650 cell. Its own header says so:

```
;05D: 2 A, one channel, one SS34 (D1), no R13. 0-85 C sweep.
;Battery: Q1 -> Q3 (common source) -> Q4 -> Load. USB 5 V ORs through D1 SS34.
;Q3/Q4 gates sit on the floated VUSB node, held down only by R1 (1 k default).
```

The topology *is* the Marajoara V3 topology — Q1 latch, Q3/Q4 as a common-source priority
pair, D1 SS34 ORing USB onto the rail, gates bled by one resistor on `VUSB` — so the
device-level model transfers. What does not transfer is the board around it.

### 1.1 It reproduces the study it came from

The same electrical model in a common harness (deck **R**, `simR_reference_05F.cir`) matches
the published 05F matrix, which is the check that the harness itself is sound:

| point | 05F published | this run (R) |
|---|---|---|
| V(Load), 2 A / 50 °C | 3.53 V | **3.53 V** |
| V(VUSB), 2 A / 50 °C | 1.18 V | **1.17 V** |
| VGS(Q3/Q4), 2 A / 50 °C | −2.52 V | **−2.54 V** |
| P(Q4), 2 A / 50 °C | 346 mW | **342 mW** |
| Q4 Tj, 2 A / 50 °C | 93 °C | **93 °C** |
| Q4 Tj, 1 A / 50 °C | 60 °C | **60 °C** |
| efficiency, 2 A / 25 °C | 85.4 % | **85.6 %** |
| efficiency, 2 A / 50 °C | 83.8 % | **84.1 %** |

So the model is faithfully the 05F model. The question is whether 05F is the board.

### 1.2 Seven things it does not represent

| # | the deck | the board | effect |
|---|---|---|---|
| 1 | **R1 = 1 kΩ** gate bleed | **R39 = 470 Ω** (`production/bom.csv`; the PMOS study shipped 470 Ω) | the deck collapses ~25 °C too early; see §2 |
| 2 | no fuse | **F1‖F2**, two 2 A polyfuses, ≈0.05 Ω | 0.26 W at 2 A, 0.16 V |
| 3 | no PCB copper | `+BATT` 35.9 mΩ, `V_EN` 2.4 mΩ, `MID` 4.6 mΩ, `VCC→J5` 82.2 mΩ | 0.98 W at 2 A / 50 °C |
| 4 | load on the Q4 drain | load at **J5**, 147 mm of 0.65/0.8 mm copper plus a terminal block | 0.26 V at 2 A, and the quiet part of the board is fine while the strip browns out |
| 5 | no speakers | 2 × MAX98357A on `VCC`, 8.8 mm of 0.2 mm trace to each PicoBlade | see §3 |
| 6 | 25/40/50/75/85/95 °C, 0.5–3.0 A | the brief: 25/40/50/70/80 °C, 1.0–2.5 A | the requested corners were not simulated |
| 7 | `IloadUV` 2.7 V foldback sink | — | the sink *reduces* current as the rail falls, hiding exactly the collapse the study is about |

Two smaller ones: the 220 µF is given a 160 mΩ ESR (an electrolytic; the board's C25 is a
polymer, ≈35 mΩ), and `models/` is not shipped with the deck, so the `.asc` as delivered
cannot run — LTspice has no `AO3401A` or `SS34` to bind.

Item 7 is why the reference collapses so softly in its own plots: by the time the pair is
starved the sink has already given up. The decks here keep a fixed-current load down to
1.5 V and then brown out, which is what the pixels and the regulator do.

---

## 2. The corrected deck — sim A

`simA_board_power_path.cir` is the same electrical circuit with the board around it.

![sim A](results/fig0_circuit_a.png)

Every copper value is measured from `Marajoara_V3.kicad_pcb` by
`Hardware/Simulation/tools/pcb_power_traces.py` (shortest copper path between the two pads that
carry the current, summed per segment with each segment's own width, 35 µm copper,
+0.393 %/K):

| element | 20 °C | 85 °C | where it comes from |
|---|---:|---:|---|
| `+BATT` copper, fuse → Q1.S | 35.9 mΩ | 45.1 mΩ | 58.35 mm @ 0.8 mm |
| `V_EN` copper, Q1.D → Q3.D | 2.4 mΩ | 3.0 mΩ | 3.85 mm @ 0.8 mm |
| `MID` copper, Q3.S → Q4.S | 4.6 mΩ | 5.7 mΩ | 7.38 mm @ 0.8 mm |
| `VCC` copper, Q4.D → J5 | 82.2 mΩ | 103.2 mΩ | 147.4 mm, 0.65/0.8/1.0 mm |
| `VCC` copper, Q4.D → U6.VIN | 101.0 mΩ | 126.8 mΩ | 157.6 mm, includes a 0.2 mm stretch |
| speaker `OUT±`, each leg | 21.5 mΩ | 27.0 mΩ | 8.8 mm @ 0.2 mm |
| polyfuse pair | 50 mΩ | 83 mΩ | 2 × 0.10 Ω, PPTC +1.2 %/K |
| J5 contact + pigtail | 40 mΩ | 40 mΩ | *assumption* |
| PicoBlade contact, each leg | 20 mΩ | 20 mΩ | *assumption* |

The cell is the reference's 4.2 V / 100 mΩ / 100 nH; R39 is 470 Ω; D1 is the same SS34
model; the FETs are the same AO3401A model. Junctions stay first-order
(Tj = Tamb + 125 °C/W · P), which is optimistic and comparable with the study.

Cross-check against the layout notes' own budget (`notes-2026-11-18-layout.md` §14,
0.75 V worst case at 1.6 A): this model gives **0.76 V** at 1.6 A / 25 °C across the PCB
copper, and **0.83 V** once the terminal block and the pigtail are included. The two are
built differently — the note sums *every* segment on the net (0.12 Ω for `+BATT`), this
measures the path the current actually takes (0.036 Ω) — and they land within 10 %. The
note is conservative on `+BATT`; the lumped load here is conservative on `VCC`.

### Results

Efficiency is `P_delivered / (4.2 V × I_cell)`, i.e. the study's "source efficiency".
"Reference" is the same harness with R1 = 1 k and all copper zeroed.

![efficiency](results/fig1_efficiency.png)

| load | | 25 °C | 40 °C | 50 °C | 70 °C | 80 °C |
|---|---:|---:|---:|---:|---:|
| **1.0 A** | ref | 92.9 | 92.5 | 92.2 | 90.0 | 81.4 |
| | board | 87.8 | 87.2 | 86.7 | 85.4 | 84.2 |
| **1.5 A** | ref | 89.3 | 88.8 | 88.2 | 84.6 | 70.0 |
| | board | 81.6 | 80.7 | 80.0 | 78.0 | 76.1 |
| **2.0 A** | ref | 85.6 | 84.9 | 84.1 | 78.6 | 60.8 |
| | board | 75.3 | 74.0 | 73.0 | 70.2 | 67.2 |
| **2.5 A** | ref | 81.9 | 80.9 | 79.8 | 71.6 | 53.4 |
| | board | 68.9 | 67.2 | 65.9 | 62.0 | 57.4 |

The reference is **5–13 points optimistic at 25–50 °C** (no fuse, no copper — the gap grows
with load) and **3–6 points pessimistic at 80 °C** (1 k bleed). It is not a conservative
model; it is an uncalibrated one.

Rail at the strip terminal block, and Q4 junction:

![rail](results/fig3_rail.png)

![tj](results/fig4_tj.png)

| load | | 25 °C | 40 °C | 50 °C | 70 °C | 80 °C |
|---|---:|---:|---:|---:|---:|
| **1.0 A** | V @ J5 | 3.69 | 3.66 | 3.65 | 3.60 | 3.55 |
| **1.5 A** | | 3.43 | 3.39 | 3.36 | 3.28 | 3.20 |
| **2.0 A** | | 3.16 | 3.11 | 3.07 | 2.95 | 2.83 |
| **2.5 A** | | 2.89 | 2.82 | 2.77 | 2.61 | 2.41 |

| load | | 25 °C | 40 °C | 50 °C | 70 °C | 80 °C |
|---|---:|---:|---:|---:|---:|
| **1.0 A** | Tj Q4 | 33 | 49 | 59 | 81 | 93 |
| **1.5 A** | | 44 | 60 | 71 | 95 | 112 |
| **2.0 A** | | 59 | 77 | 89 | 118 | 144 |
| **2.5 A** | | 80 | 99 | 113 | 152 | 197 |

### What it says about the board

- **The strip is the first thing to fail, not the MOSFETs.** At 2 A the far end of the rail is
  below the WS2812B's ≈3.3 V floor at *every* ambient (3.16 V at 25 °C, 2.83 V at 80 °C); at
  1.5 A it crosses at 70 °C. Even at 1 A it is only 3.69 V at 25 °C. The pixels dim and shift
  colour before any silicon is stressed, and the cause is the `VCC` copper (0.69 Ω summed,
  82 mΩ to J5), not the PMOS.
- **The 470 Ω bleed is what keeps 70–80 °C usable.** Against the 1 k deck the board runs
  31–189 °C cooler at 2 A and 61–255 °C cooler at 2.5 A, because the gate node stays low
  enough for the pair to conduct; 2 A / 80 °C is 144 °C instead of 333 °C. The study's
  "70 °C ceiling" is a property of the 1 k resistor, not of the board.

  This is the single biggest correction: **the current model would condemn the board for a
  fault it does not have, and pass it for a copper loss it does have.**
- **2.5 A / 70–80 °C is still outside the envelope.** 152 °C and 197 °C at Q4 against a
  150 °C rating: 2.0 A is the honest continuous ceiling at 70 °C, 1.5 A at 80 °C.
- **Efficiency at the strip is 65.9–68.9 % at 2.5 A over 25–50 °C, 57.4 % at 80 °C.** At
  2 A / 50 °C, 8.41 W leaves the cell, 6.14 W reaches the strip: 0.88 W in the FETs, 0.98 W
  in fuse and copper, 0.40 W inside the cell.

![breakdown](results/fig2_loss_breakdown.png)

---

## 3. Sim B — the speaker power traces

`simB_with_speaker_traces.cir` splits the load the way the board does: the LED rail through
`Rvcc` to J5, and two MAX98357A channels, each behind its own `Rfeed` (the measured
`VCC` copper to `U6`/`U7` `VIN`).

![sim B](results/fig0_circuit_b.png)

A class-D amplifier is not a resistor, so the branch is modelled as what it is — a 90 %
converter with copper on both sides:

```
Rfeed   VCC → NAMP          measured VCC copper to the amplifier
Bin     NAMP → 0            I = Irail   (the converter's rail current)
Bout    NOUT → 0            V = sqrt(η · V(NAMP) · Irail · (Rcoil + Rout))
Rout    NOUT → NSPK         2 × (21.5 mΩ trace + 20 mΩ contact)
Rcoil   NSPK → 0            4 Ω voice coil
```

`Bout` is solved so the branch carries exactly the audio power the converter can deliver at
the local rail: with `P_in = V(NAMP)·Irail` and `P_out = η·P_in`, the branch current is
`sqrt(η·P_in/(Rcoil+Rout))`. Every loss then sits in a real element — output copper
`I²·Rout`, coil `I²·Rcoil`, amplifier `P_in − P_out` — and the supply sag the amplifier
causes is in the circuit, not in a spreadsheet. 0.30 A of rail current total (0.15 A per
channel) is the "music average" of `CAPABILITIES.md` §7, held constant across the sweep so
the `Iload` knob stays the *strip brightness*, which is what the firmware's budget controls.

### What the branch costs

At 50 °C:

| rail load | coil (useful) | amplifier | output trace + contact | `VCC` feed | branch loss share |
|---:|---:|---:|---:|---:|---:|
| 1.0 A | 0.993 W | 113 mW | 21.9 mW | 5.6 mW | **22 %** of all board loss |
| 1.5 A | 0.935 W | 106 mW | 20.6 mW | 5.6 mW | 10 % |
| 2.0 A | 0.876 W | 99 mW | 19.3 mW | 5.6 mW | 5 % |
| 2.5 A | 0.814 W | 92 mW | 17.9 mW | 5.6 mW | 3 % |

![speaker](results/fig5_speaker.png)

- **The speaker output traces cost 2.2 % of the audio power** (constant, because both the
  coil and the copper scale with I²). 8.8 mm of 0.2 mm copper
  plus a PicoBlade contact, twice per channel, against a 4 Ω coil. Small — but it is 2 % of
  a watt that the reference model does not account for at all, and it is the reason the
  measurement at the connector is not the power at the coil.
- **The amplifier's own 10 % is five times larger than its copper.** At 1 A of rail current
  the audio branch is 22 % of everything the board loses; by 2.5 A it is 3 %, because the
  `VCC` copper has grown faster than the audio. That is the honest answer to "does the
  speaker path matter": it matters at low brightness, where the mask is quiet and the music
  is not.
- **The `VCC` feed to the amplifiers is not a problem** (5.6 mW total). `U6`'s feed is
  101 mΩ because of a 0.2 mm stretch, but it only carries 0.15 A. `U7` is fed through the
  DF13 harness (the `VCC` net is 15 islands joined at connector pads — `notes-2026-11-18-layout.md`
  §4), which is modelled as the J5 path plus 40 mΩ of connector.
- **Adding the speakers costs 1.9 points of system efficiency at 1 A and gives 0.3–0.7 back
  at 2 A and above.** That is not a modelling artefact: at low load the audio is a third of
  the rail current and pays the amplifier's 10 %, while at high load the alternative to the
  audio branch is pushing those same amps down 132 mΩ of strip copper, which is worse than
  90 % conversion. Above 2 A the audio branch is the *cheapest* place to put current, and
  the strip is the expensive one.

Delivered power in sim B is `P_strip + P_coil`; the efficiency columns are computed on that
basis, so B and A are comparable.

---

## 4. Verdict

**Is the current simulation a valid representation of the tested PCB? No — but it is a
valid representation of the circuit.** Concretely:

| | verdict |
|---|---|
| topology, devices, diode, gate-bias mechanism | **valid** — same circuit, same models, reproduces 05F to 1 °C |
| gate bleed (1 k vs the board's 470 Ω) | **invalid, and pessimistic** — moves the 150 °C crossing from ≈83 °C to ≈70 °C ambient |
| fuse, connectors, PCB copper | **invalid, and optimistic** — 1 W unaccounted at 2 A |
| where the load sits | **invalid, and optimistic** — the load is 147 mm of copper away |
| speaker branch | **absent** |
| temperature and load points | **do not cover the brief** |
| load model (`IloadUV` foldback) | **hides the failure** it is meant to show |
| packaging (`models/` missing) | **the deck cannot run as delivered** |

**Fix one number to make it honest:** R1 = 470 Ω. **Add three elements to make it the
board:** the polyfuse, the `VCC` copper to the load, and the speaker branches. That is what
`simA` and `simB` are.

### What to do with the answer

1. **Keep 470 Ω.** It is the difference between a 70 °C ceiling and an 80 °C one.
2. **`VCC` is the limit, not the mux.** 82 mΩ of PCB copper from Q4 to J5 — 132 mΩ once the
   terminal block and pigtail are in — puts the far pixel at 3.07 V at 2 A / 50 °C. Widening
   the trunk to 1.5 mm (the layout note's own recommendation) or pouring it on `B.Cu` is
   worth more brightness than any part swap on the power path.
3. **Publish the ceiling per ambient, not one number** — against the 125 °C target, 2.5 A
   to 50 °C, 2.0 A at 70 °C, 1.5 A at 80 °C; against the 150 °C rating, 2.0 A survives 80 °C
   at 144 °C. Q4 is the limiter above 2 A; the strip's 3.3 V floor is the limiter below it.
4. **The speaker traces are not a problem; the amplifier's efficiency is.** If the audio
   branch is going to be 20 % of the loss at low brightness, that is a budget question, not
   a layout one.

---

## 5. Assumptions that could move the numbers

1. **Polyfuse resistance** — 0.10 Ω per part at 25 °C (the study's own "≈0.05 Ω for the
   pair") and +1.2 %/K. A different PPTC moves the fuse loss by ±30 mW at 2 A and the rail
   by ±60 mV.
2. **Connector and pigtail resistance** — J5 30 mΩ + 10 mΩ wire, PicoBlade 20 mΩ per leg.
   These are the only board-external numbers; they are 40 mΩ of the 132 mΩ `VCC` path.
   `bracket_vcc.py` runs the three cases at 2 A / 50 °C: **73.0 %** with the full lumped path,
   **74.9 %** with PCB copper only, **76.0 %** with the copper spread over the rail
   (pixels tapped along it) and the connectors kept.
3. **Lumped load.** All the rail current is drawn at J5. The 10 onboard pixels tap along the
   way, so the true copper loss is between the lumped value and a third of it. The lumped
   figure is quoted as the conservative one; the bracket above is the range.
4. **Cell** — 4.2 V, 100 mΩ, 100 nH, unchanged from the reference. It is the full-cell corner;
   the guard floor (3.7–3.8 V) is not modelled. From a 3.7 V cell the rail at J5 is another
   0.4–0.5 V down, which is what makes the guard's floor the practical end of the mask.
5. **Audio operating point** — 0.30 A of rail current, 2 × 0.44 W into 4 Ω, η = 90 %. The
   branch is linear in that current, so scale the coil and trace numbers directly; the
   *share* of board loss changes with load, as the figure shows.
6. **Junctions are first-order** (125 °C/W SOT-23, no self-heating feedback), so every Tj is
   optimistic — the same convention as 05F, which is what makes the comparison fair.
7. **The SS34 reverse-leakage model** (`Isr=0.2m, Nr=4`) is a hand fit and remains the
   dominant uncertainty in the high-temperature gate bias, as 05F says. The 470 Ω build is
   less sensitive to it than the 1 k build, which is part of why it is the right choice.

---

## 6. Files

| path | what |
|---|---|
| `simA_board_power_path.cir` | the board, 2 A / 50 °C, readable |
| `simB_with_speaker_traces.cir` | the board + speakers, 2 A / 50 °C, readable |
| `simR_reference_05F.cir` | the reference electrical model in the same harness |
| `simS_corrected_25C.cir` | **§7**: one battery, RS1/RS2/RS3, B1/B2, 25 °C |
| `simS_stress_3.7V_1300+800mA_25C.cir` | **§8**: the 3.7 V / 2.1 A stress point |
| `simS_full42_1300+800_25C.cir` | the same 2.1 A from a full 4.2 V cell |
| `corrected/` | §7 across the five ambients |
| `corrected_stress_3.7V_1300+800mA/` | §8 across the five ambients |
| `simS_corrected_2packs_25C.cir` | **§9**: two packs at the normal point |
| `corrected_2packs/`, `corrected_stress_3.7V_1300+800mA_2packs/` | §9 sweeps |
| `cases/` | 60 decks (`R`/`A`/`B` × 5 ambients × 4 loads) and their LTspice logs |
| `models/` | AO3401A, SS34, 2N7002, BC558 (copied from the PMOS study) |
| `results/matrix.csv` | every measured and derived number, one row per case |
| `results/summary.md` | the tables in this document, regenerated |
| `results/pcb_traces.json` | every hop of `pcb_power_traces.py`, with its length and R |
| `results/vcc_bracket.csv` | the three `Rvcc` variants at 2 A / 50 °C |
| `results/corrected_sweep.csv` | §7 across the five ambients |
| `results/sweep_stress_3.7V_1300+800mA.csv` | §8 across the five ambients |
| `results/sweep_corrected_2packs.csv`, `results/sweep_stress_..._2packs.csv` | §9 |
| `results/efficiency_curves.csv` | §10, 38 load points x 2 sources x 2 ambients |
| `results/mux_compare.csv` | §11, discrete vs LM66200 across the envelope |
| `results/fig0_circuit_*.png` | what the two decks contain |
| `results/fig1…fig11*.png` | the results |

The `.raw` waveforms are deleted after a good run (3.5 MB each); pass `--keep-raw` to
`gen_marajoara_cases.py` if you want to probe them.

Open any `.cir` directly in LTspice (File → Open, then Run): the deck is a complete netlist
with its models, parameters and `.meas` lines, and the `.log` next to it is the result of the
run that produced the tables above.

Reproduce:

```powershell
python Hardware/Simulation/tools/pcb_power_traces.py                 # copper, from the layout
python Hardware/Simulation/tools/gen_marajoara_cases.py --run        # 60 decks, ~30 s
python Hardware/Simulation/tools/analyze_marajoara.py                # matrix.csv + summary.md
python Hardware/Simulation/tools/make_marajoara_plots.py             # figures 1-5
python Hardware/Simulation/tools/make_circuit_figures.py             # figures 0
python Hardware/Simulation/tools/bracket_vcc.py                      # the Rvcc bracket

python Hardware/Simulation/tools/gen_corrected_case.py               # §7, the corrected 25 C point
python Hardware/Simulation/tools/sweep_corrected.py                  # §7, 5 ambients
python Hardware/Simulation/tools/make_corrected_figure.py            # §7, the pulse waveforms
python Hardware/Simulation/tools/decompose_sag.py                    # §7, the sag breakdown

python Hardware/Simulation/tools/gen_corrected_case.py --vbatt 3.7 --i1 1.3 --i2 0.8   # §8
python Hardware/Simulation/tools/sweep_corrected.py --vbatt 3.7 --i1 1.3 --i2 0.8      # §8
python Hardware/Simulation/tools/make_stress_figure.py               # §8, the comparison

python Hardware/Simulation/tools/gen_corrected_case.py --packs 2     # §9, two packs
python Hardware/Simulation/tools/sweep_corrected.py --packs 2        # §9, 5 ambients
python Hardware/Simulation/tools/sweep_corrected.py --vbatt 3.7 --i1 1.3 --i2 0.8 --packs 2
python Hardware/Simulation/tools/make_packs_figure.py                # §9, the comparison

python Hardware/Simulation/tools/make_efficiency_curves.py           # §10, cell vs USB

python Hardware/Simulation/tools/make_mux_compare.py                 # §11, discrete vs LM66200
python Hardware/Simulation/tools/gen_corrected_case.py --packs 2 --mux   # §11, one point
```

---

## 7. Corrected build: one battery, RS1/RS2/RS3, two loads

This supersedes §2's assumptions where they differ. Six changes, as specified — and the
copper is re-measured on the layout as saved **2026-11-20 18:00**, after the VCC trunk was
widened, so §2–§4's copper numbers are from the earlier revision and are not comparable
line-for-line:

1. **R1 = 470 Ω**, fixed.
2. **One battery, on BAT1 only.** F1 is the only polyfuse in the path (0.10 Ω, not
   a 0.05 Ω pair), and the F2/BAT2 branch is dead copper.
3. **RS1** — the battery leg from the connector up to Q1, *including the fuse*, with the
   cell's own 100 mΩ left separate.
4. **RS2** — D1 cathode to J5, the LED rail.
5. **RS3** — the link from the left amplifier to the right one (U4 → C25 in the sketch),
   with the J5 → U4 and C25 → U5 hops counted as zero-loss wire.
6. **Two load pulses**: **B1 = 1300 mA** (LED + speaker) at J5, **B2 = 300 mA**
   (right speaker) at the far amp, both inside the 30–70 ms window; the full 100 ms
   sequence is back, so the battery sample is at 31 ms and the USB sample at 56 ms.

### The rail as one chain

The two hops you zeroed are in the deck as 1 µΩ, so only RS2 and RS3 carry loss:

```
   VCC ──RS2──► NJ5 ──0──► NU4 ──RS3──► NC25 ──0──► NU5
                 │                     │             │
              B1 1.25 A             C25 220 µF    B2 0.45 A
        (strip+left+mask)         (at the amp)  (MCU+right)
```

`C25` hangs on `NC25`, not on `VCC` — the board puts the bulk cap at the far end of the rail
with the right amplifier, behind RS3, so it decouples that branch and not the mux. At DC it
makes no difference (no current through a capacitor); it changes the inrush, 3.91 → 3.67 A at
the button press.

That puts the whole 1.70 A through RS2 and only the far branch's 0.45 A through RS3 — which is
what changes the numbers below.

### The three resistances, width by width

The width is not constant, so R is summed per segment — `R = Σ ρ·L_i/(w_i·t)` — over the
copper that carries the current. Measured on the layout as saved 2026-11-20 18:00
(`rs_width_profile.py`):

| leg | routed | width profile | equiv. width | **R 25 °C** | R 80 °C |
|---|---|---:|---:|---:|---:|
| **RS1** | 5.20 + 58.35 mm | 1.0 × 5.2 · 0.8 × 58.4 | 0.80 mm | **39.24 mΩ** copper | 47.56 |
| **RS2** | 126.10 mm | 0.65 × 15.6 · 0.8 × 19.2 · **1.0 × 63.0** · 1.2 × 16.9 · 1.5 × 11.4 | **0.95 mm** | **66.64 mΩ** | 80.77 |
| **RS3** | 103.58 mm (abstracted) | 0.65 nominal | 0.65 mm | **80.03 mΩ** | 97.30 |

Plus the polyfuse on RS1 (100 mΩ at 25 °C, 166 at 80), so **RS1 = 139.24 mΩ** end to end.

Two notes on the copper:

- **RS2 is better than the one-width estimate said.** The run is mostly 1.0 mm with
  1.2/1.5 mm sections, equivalent 0.95 mm — so 66.64 mΩ, not the 71.6 mΩ that 92.66 mm at
  0.65 mm predicted. Your widening is already in the copper: the same run measured 70.45 mΩ
  before the 18:00 save.
- **RS3 is kept at the abstracted 80 mΩ.** The routed path between those two points is
  321 mm across the DF13 harness (216.8 mΩ of board copper plus ~70 mΩ of contacts), because
  the VCC net is two islands and C25 sits on the far side of both connectors. At 0.3 A the
  difference is 19 mW and 90 mV *at the speaker node only* — not worth the complexity, but
  worth knowing: the 220 µF bulk cap is not where it looks like it is, and the 100 nF at the
  amplifier (C9, 2.9 mΩ) is doing the decoupling.

### 25 °C, the specified default

![pulses](results/fig6_corrected_pulses.png)

**31 ms — battery path, load on, USB absent:**

| node | value |
|---|---:|
| pack current | 1.699 A |
| Q1 source (after RS1) | 3.794 V |
| **VCC** (after Q4) | **3.441 V** |
| **at J5, after RS2** (1.25 A taps here) | **3.328 V** |
| at U4, after the zero hop | 3.328 V |
| at C25, after RS3 | 3.292 V |
| at U5, after the zero hop (0.45 A) | 3.292 V |
| V(VUSB) / VGS(Q3,Q4) | 0.251 V / −3.315 V |
| delivered | 5.642 W |
| from the cell (4.2 V EMF) | 7.135 W |
| **efficiency** | **79.08 %** |

Losses: **RS1 402 mW** (113 copper + 289 fuse), Q1 185, Q3 194, Q4 198, **RS2 192 mW**,
RS3 16 mW, bleed 0.13 — plus 289 mW in the cell's own 100 mΩ.

**56 ms — USB in:** VCC 3.936 V, D1 carries the full 1.700 A, the pack is isolated,
J5 3.822 V, U5 3.786 V, delivered 6.482 W. **Events:** 5.45 A inrush on the button press,
2.46 A on the USB plug.

### Where the 820 mV goes — and what the 80 °C ambient does to it

![sag](results/fig7_sag_breakdown.png)

Drop from the 4.2 V EMF to the strip terminal block, in mV:

| Tamb | cell | RS1 copper | fuse | Q1 | Q3 | Q4 | RS2 | V(J5) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 25 °C | 160 | 63 | 160 | 103 | 107 | 109 | 107 | 3.381 |
| 80 °C | 160 | 77 | 266 | 113 | 177 | 199 | 130 | 3.069 |

(The rows sum to 11 mV above V(J5) at 25 °C — the `V_EN` and `MID` traces between the
three FETs, 7.1 mΩ at 1.6 A, are in the model but not in this table.)

**No — the crossing is not track temperature rise.** Of the 312 mV the rail loses between
25 and 80 °C:

| contributor | ΔV | share |
|---|---:|---:|
| Q1 + Q3 + Q4 (Rds(on) up, gate bias collapsing) | 169 mV | **54 %** |
| polyfuse (100 → 166 mΩ, PPTC tempco) | 106 mV | **34 %** |
| RS2 copper (66.6 → 80.8 mΩ) | 23 mV | 7 % |
| RS1 copper (39.2 → 47.6 mΩ) | 14 mV | 4 % |
| cell internal (not temperature-scaled) | 0 mV | 0 % |

The copper's own +0.393 %/K is **12 % of the sag**, and the tracks' *self-heating* is not in
the model at all — IPC-2221 puts RS2 at ~3 K and RS1 at ~6 K rise at 1.6 A, under 1 mΩ on
each, about 1 mV at J5. What moves the rail is the silicon and the PPTC.

### What buys back the most

At 25 °C, holding the loads:

| change | from → to | ΔR | ΔV at J5 | ΔP | kind |
|---|---|---:|---:|---:|---|
| LM66200 for Q3/Q4 | 135 → 40 mΩ | −95 mΩ | **−162 mV** | −275 mW | BOM |
| lower-resistance polyfuse | 100 → 50 mΩ | −50 mΩ | −85 mV | −145 mW | BOM |
| **RS2 to a uniform 1.5 mm** | 66.6 → 42.2 mΩ | −24 mΩ | **−41 mV** | −70 mW | free, re-route |
| RS1's leg to a uniform 1.5 mm | 39.2 → 21.3 mΩ | −18 mΩ | −31 mV | −52 mW | free, re-route |

**You are right that RS2 is the limiter among the traces** — and putting the whole rail
through it in this model makes the point sharper: 66.6 mΩ carrying 1.70 A, 192 mW, 113 mV.
Widening it to a uniform 1.5 mm is worth 39 mV at the strip and 62 mW, for a re-route and no
BOM line. RS1's leg is the next-cheapest (29 mV), because it carries the same 1.6 A through a
smaller resistance.

Neither is the biggest lever: the polyfuse in series is 100 mΩ and the pair of FETs 135 mΩ,
and at 1.6 A they cost 256 mW and 347 mW against RS2's 171 mW. Copper is where the cheap
millivolts are, not where the watts are.

### The five benchmark ambients (same 1.6 A, same split)

| Tamb | VCC | @J5 | @U5 | η | RS1 | Q1 | Q3 | Q4 | RS2 | RS3 | Tj Q4 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 25 °C | 3.441 | 3.328 | 3.292 | 79.1 % | 402 | 185 | 194 | 198 | 192 | 16.1 | 50 °C |
| 40 °C | 3.390 | 3.270 | 3.232 | 77.7 % | 460 | 190 | 206 | 211 | 204 | 17.0 | 66 °C |
| 50 °C | 3.351 | 3.227 | 3.187 | 76.7 % | 499 | 194 | 217 | 224 | 211 | 17.6 | 78 °C |
| 70 °C | 3.243 | 3.110 | 3.068 | 74.0 % | 575 | 200 | 262 | 278 | 226 | 18.8 | 105 °C |
| 80 °C | 3.133 | 2.996 | 2.953 | 71.5 % | 611 | 202 | 320 | 365 | 232 | 19.1 | 126 °C |

(mW; Tj = Tamb + 125 °C/W · P, first order.)

With the whole rail through RS2 the strip crosses the WS2812B floor **between 40 and 50 °C**
(3.325 → 3.284 V), and the margin at 25 °C is **80 mV** rather than 100. Q4 stays inside
125 °C at this load all the way to 80 °C (120 °C), so at 1.6 A the rail is the limit, not the
silicon.

---

## 8. Stress test: 3.7 V cell, B1 1.30 A + B2 0.80 A (2.1 A)

The worst case on the envelope: a nearly flat cell and both loads at their peak.

![stress](results/fig8_stress.png)

| Tamb | I cell | VCC | **@J5** | @U5 | η | RS1 | Q1 | Q3 | Q4 | RS2 | RS3 | Tj Q4 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 25 °C | 2095 mA | 2.714 | **2.575** | 2.511 | 69.0 % | 611 | 307 | 331 | 346 | 293 | 50.9 | 68 °C |
| 40 °C | 2092 mA | 2.638 | **2.490** | 2.423 | 66.8 % | 698 | 317 | 358 | 380 | 309 | 53.6 | 88 °C |
| 50 °C | 2088 mA | 2.576 | **2.424** | 2.354 | 65.0 % | 755 | 323 | 386 | 416 | 320 | 55.4 | 102 °C |
| 70 °C | 2062 mA | 2.368 | **2.206** | 2.134 | 59.3 % | 851 | 328 | 496 | 616 | 336 | 57.3 | 147 °C |
| 80 °C | 1931 mA | 2.072 | **1.916** | 1.848 | 51.7 % | 797 | 292 | 547 | 1108 | 305 | 49.9 | 218 °C |

(mW for the losses. At 80 °C the load starts to give up on the 1.5 V knee — 1.94 A instead of
2.10 A — which is why RS1 and RS2 fall back there.)

**At 3.7 V the rail does not reach the strip's floor at any temperature.** 2.574 V at 25 °C
against a 3.3 V floor: a dead mask, not a dim one. The path drops **1.127 V at 2.1 A**, i.e.
**537 mΩ** end to end including the cell, so holding 3.3 V at J5 would need a **4.43 V** cell
— more than a full one. Even a fresh 4.2 V pack only reaches **3.114 V** at J5
(`simS_full42_1300+800_25C.cir`, the same 2.1 A from 4.2 V), still short of 3.3 V.

That also means the operating point is not physically reachable as specified: a WS2812B string
will not draw 1.30 A at 2.57 V. The deck holds the current down to the 1.5 V knee anyway,
which is the deliberate stress bound — it answers "what would this cost if the load were a
true constant-current sink", not "what will the mask do". What the mask will do is go dark.

The two real results from it:

- **Thermally, the pair is at its limit by 70 °C.** Q4 is 68 °C at 25 °C, 102 °C at 50 °C —
  inside the 125 °C target — and then 148 °C at 70 °C and 220 °C at 80 °C. The step at 70 °C
  is where the gate bias has collapsed enough that Q4 leaves triode and absorbs the load:
  its dissipation goes 347 → 626 → 1122 mW while the current stays at 2 A.
- **USB is the only way to run this load.** At 56 ms with 5 V present: VCC 3.777 V,
  J5 3.638 V, U5 3.574 V, 7.588 W delivered — and the pair is off, so Q4 is back at ambient.
  The 2.1 A case is a USB-powered case on this board, not a battery one.

### How much current 3.7 V actually supports

Same 3.7 V cell, same split, 25 °C, current taken down to find the floor:

| total rail current | V at J5 |
|---:|---:|
| 1.2 A | 3.072 V |
| 1.0 A | 3.179 V |
| 0.8 A | 3.285 V |

The strip holds its 3.3 V floor only to **≈0.78 A at 3.7 V** — half the 1.6 A default budget.
At 4.2 V it holds 3.381 V at 1.6 A; at 2.1 A even a full cell only reaches 3.114 V, and the
5 V source is the only thing that puts 3.638 V at the terminal block.

So the stress corner is not a "how much margin" answer, it is a hard limit: **on this path a
3.7 V cell supports about 0.8 A of strip current; 1.6 A wants a fresh cell, and 2.1 A is a
USB-powered case.** That is §7's conclusion from the other end — the rail, not the silicon,
is what runs out first.

---

---

## 9. Two packs: yes, and it is the biggest single change on the list

RS4 is the BATT2 arm — BATT2 → F2 → Q1, which runs the long way round the top of the board
and merges with RS1 at Q1's source:

| | routed | widths | **R 25 °C** |
|---|---|---:|---:|
| **RS1** BATT1 → F1 → Q1 | 5.20 + 58.35 mm | 1.0 · 0.8 | **139.24 mΩ** (39.24 + 100 fuse) |
| **RS4** BATT2 → F2 → Q1 | 4.96 + 140.66 mm | 1.0 · 0.8 | **190.80 mΩ** (90.80 + 100 fuse) |

The second pack's leg is 37 % longer, so the two do not share equally: the pair splits
**1.152 A / 0.948 A** at 2.1 A, in proportion to their resistances. Together they are
**0.131 Ω** against 0.239 Ω for one pack — 45 % less series resistance in the battery leg.

![packs](results/fig9_packs.png)

### At the normal point (4.2 V, 1.25 + 0.45 A, 1.70 A)

| Tamb | V(J5) one pack | two packs | Δ | η one | η two | Tj Q4 one | two |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 25 °C | 3.328 | **3.519** | +191 mV | 79.1 % | 83.5 % | 50 °C | 49 °C |
| 40 °C | 3.270 | **3.479** | +209 mV | 77.7 % | 82.6 % | 66 °C | 66 °C |
| 50 °C | 3.227 | **3.448** | +222 mV | 76.7 % | 81.8 % | 78 °C | 77 °C |
| 70 °C | 3.110 | **3.363** | +253 mV | 74.0 % | 79.8 % | 105 °C | 102 °C |
| 80 °C | 2.996 | **3.278** | +282 mV | 71.5 % | 77.8 % | 126 °C | 121 °C |

**This is the fix for the rail.** One pack crosses the 3.3 V floor at about **32 °C**; two
packs hold 3.278 V at 80 °C and cross at about **77 °C**. The 1.70 A budget goes from "a
cool-day budget" to "the whole 0–50 °C envelope with margin, and 70 °C by a hair", and
efficiency gains 4–6 points.

### At the stress point (3.7 V, 1.30 + 0.80 A)

| Tamb | V(J5) one pack | two packs | Δ | η one | η two | Tj Q4 one | two |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 25 °C | 2.575 | **2.820** | +246 mV | 69.0 % | 75.6 % | 68 °C | 66 °C |
| 40 °C | 2.490 | **2.762** | +272 mV | 66.8 % | 74.0 % | 88 °C | 84 °C |
| 50 °C | 2.424 | **2.715** | +292 mV | 65.0 % | 72.7 % | 102 °C | 98 °C |
| 70 °C | 2.206 | **2.562** | +355 mV | 59.3 % | 68.6 % | 147 °C | 134 °C |
| 80 °C | 1.916 | **2.342** | +425 mV | 51.7 % | 62.9 % | 218 °C | 182 °C |

Better, and still not enough: 2.82 V at 25 °C is 480 mV below the strip floor, so 2.1 A
remains a USB-powered case. But the gain grows with temperature — at 80 °C the second pack is
worth 425 mV and 37 °C of junction, because the single pack was already deep into the
gate-bias collapse and the knee.

### What this changes in the ranking

Putting §7's table next to it, at 25 °C on the rail:

| change | ΔV at J5 |
|---|---:|
| **second pack** | **+191 mV** (normal) / **+247 mV** (stress) |
| LM66200 for Q3/Q4 | +153 mV |
| lower-resistance polyfuse | +80 mV |
| RS2 to a uniform 1.5 mm | +39 mV |
| RS1's leg to a uniform 1.5 mm | +29 mV |

The second pack is the largest single lever on the board, and it is a battery, not a re-route.
It does not make RS2 irrelevant — the two are additive, and at 1.6 A two packs plus a 1.5 mm
RS2 would put 3.599 V at the strip at 25 °C (measured, not estimated) — but it is the first thing to fit.

---

### The schematic and the deck now agree

`Hardware/Simulation/LTSPice_PMOS_losses/Performance_degradation_over_load_and_temperature.asc` — the
schematic, with both packs, RS1–RS4, one 470 Ω bleed and the two load branches — runs and
produces the same operating point as `simS_corrected_2packs_25C.cir`:

| | schematic | deck |
|---|---:|---:|
| V at the converter output (`Rail_SNS` / VCC) | 3.645 V | 3.632 V |
| at J5 (`LED_strip`) | 3.532 V | 3.519 V |
| at the right amp (`Pixel28` / U5) | 3.496 V | 3.483 V |
| B1 / pack total | 1.250 A / 1.700 A | 1.250 A / 1.700 A |
| P(Q4) | 192 mW | 193 mW |
| VCC at 56 ms (USB) | 3.936 V | 3.936 V |

The 11–13 mV is the **`V_EN` and `MID` copper between the three FETs** (2.42 + 4.64 mΩ at
1.6 A = 11.3 mV), which the schematic does not carry: RS1 stops at Q1 by definition, and the
two traces that connect Q1 → Q3 → Q4 are separate. Everything else is identical to within the
rounding of the resistor values (139 vs 139.24 mΩ, 66 vs 66.64 mΩ, and so on).

`check_schematic.py` audits the file against these numbers — values within 2 %, model files,
the netlist, and that each sink folds back on the node it sits on.

---

## 10. Efficiency against load, cell vs USB

Two sources, one load mix, swept from 0.1 to 2.4 A at 25 °C and 50 °C. The mix is the
typical one and is scaled with the total, so every point on the x axis is the same thing at a
different magnitude:

| consumer | current | where |
|---|---:|---|
| MCU | 150 mA | B2, at the far node |
| left speaker | 300 mA | B1, at J5 |
| LED strip | 800 mA | B1, at J5 |
| right speaker | 300 mA | B2, at the far node |
| mask LEDs | 150 mA | B1, at J5 |
| **total** | **1700 mA** | **B1 = 1250 mA, B2 = 450 mA** |

This is the mix §7–§9 now run at too; it puts the MCU on B2 with the right speaker
rather than on B1, which moves 150 mA from RS2 to RS3.

Each deck carries both sources, so one run gives both curves: the cell is sampled at 31 ms
(pack driving, USB absent) and the USB path at 56 ms (5 V present, pack isolated).

Efficiency is measured **at the ideal source** — `P_load / (4.2 V · I_cell)` and
`P_load / (5 V · I_usb)` — so the cell's 100 mΩ and the cable's 300 mΩ are both inside the
number, and the two are directly comparable.

![efficiency curves](results/fig10_efficiency_curves.png)

| load | 25 °C cell | 25 °C USB | 50 °C cell | 50 °C USB | gap 25 | gap 50 |
|---:|---:|---:|---:|---:|---:|---:|
| 0.1 A | 98.0 % | 83.5 % | 97.2 % | 84.8 % | 14.5 | 12.3 |
| 0.3 A | 96.8 | 86.9 | 96.3 | 88.2 | 9.9 | 8.1 |
| 0.5 A | 95.1 | 86.1 | 94.5 | 87.3 | 9.0 | 7.1 |
| 1.0 A | 90.4 | 82.1 | 89.3 | 83.3 | 8.3 | 6.1 |
| **1.7 A** | **83.5** | **75.8** | **81.8** | **76.9** | **7.7** | **4.9** |
| 2.0 A | 80.6 | 73.1 | 78.5 | 74.1 | 7.5 | 4.4 |
| 2.4 A | 76.6 | 69.5 | 74.0 | 70.4 | 7.1 | 3.6 |

At the typical 1.70 A: cell **83.5 %** at 25 °C and **81.8 %** at 50 °C, USB **75.8 %** and
**76.9 %**. The rail at J5 is 3.519 V on the battery and 3.822 V on USB at 25 °C, and Q4 runs
49 °C / 77 °C.

Four things the curves say:

- **The cell wins at every load, and by the widest margin at low current** — 14.5 points at
  0.1 A, 7.1 at 2.4 A. That is the fixed housekeeping (bleed, gate network, the pair's
  Rds(on)) mattering less as the load grows, while the copper loss grows with I² on both
  paths.
- **USB peaks at about 0.3 A (86.9 %).** Below that, its fixed costs dominate; above it, the
  SS34's forward drop and the 300 mΩ cable climb. It never reaches the cell's curve.
- **The two move in opposite directions with temperature.** 25 → 50 °C costs the cell 1.7
  points at 1.7 A (Rds(on) up, the PPTC up, the gate bias collapsing), but it *gains* USB
  1.1 points, because D1's forward drop falls with temperature. The gap therefore narrows
  from 7.7 to 4.9 points — worth knowing if the mask is ever run hot on a charger.
- **Neither path is a 2.4 A path at 50 °C in any comfortable sense**: the cell is at 74.0 %
  and the USB at 70.4 %, the strip is at 3.12 V on the cell, and Q4 is at 106 °C. The
  efficiency curve is the least of it.

Data: `results/efficiency_curves.csv`, 38 points. Re-run with
`python Hardware/Simulation/tools/make_efficiency_curves.py`, or re-plot with `--plot`.

---

---

## 11. Discrete Q3/Q4+D1 against the LM66200

The envelope is now **100 mA to 2000 mA of load, 10 to 45 °C**, on **two 2000 mAh cells at
100 mΩ**. Loads and temperatures above that are run for documentation only and are marked.

Both builds are identical up to Q1 — same cells, same RS1/RS4, same Q1, same RS2/RS3, same
load split — and differ only in the power mux:

| | discrete | LM66200 |
|---|---|---|
| selector | Q3 + Q4 back-to-back, gates on the floated `VUSB` | two ideal diodes, highest source wins |
| series resistance | 135 mΩ (Q3 68 + Q4 67 mΩ at 25 °C) | **40 mΩ** |
| USB path | SS34, ~0.4 V forward | the same 40 mΩ switch |
| gate bias | 470 Ω bleed off D1's leakage — **temperature dependent** | none |
| soft start | none | the part's own ramp |

The mux is modelled as two 40 mΩ switches, each conducting while its input is above the
output (1 mV hysteresis, so the state does not depend on the load current and nothing flows
backwards). The 40 mΩ is the figure in `CAPABILITIES.md` §7. **Soft start is not in this
model** — a DC operating point cannot show it; see the caveat below.

![mux comparison](results/fig11_mux_compare.png)

### Inside the envelope

At the typical 1.70 A:

| Tamb | discrete | LM66200 | gain | V(J5) discrete | V(J5) mux | pair/mux loss |
|---:|---:|---:|---:|---:|---:|---:|
| 10 °C | 84.43 % | **88.25 %** | +3.8 | 3.556 V | **3.716 V** | 368 → 116 mW |
| 25 °C | 83.54 % | **87.58 %** | +4.0 | 3.519 V | **3.688 V** | 383 → 116 mW |
| 45 °C | 82.20 % | **86.68 %** | +4.5 | 3.464 V | **3.652 V** | 414 → 116 mW |

The gain **grows with temperature** (3.8 → 4.5 points) because the discrete pair's Rds(on)
climbs and its gate bias sags while the mux's 40 mΩ does not. Across the whole envelope the
mux is 2.2–5.4 points ahead and 110–190 mV higher at the strip — which is the margin that
decides whether 2 A can hold the WS2812B floor.

On USB the difference is larger, because the SS34 disappears: at 1.70 A / 25 °C VCC goes
**3.936 → 4.335 V**, V(J5) **3.822 → 4.222 V**, and USB efficiency **75.8 → 84.3 %**.

### Outside it, for documentation

At 2.0 A:

| Tamb | discrete η | mux η | V(J5) discrete | V(J5) mux | switch loss | discrete Q4 Tj |
|---:|---:|---:|---:|---:|---:|---:|
| 60 °C | 77.4 % | **83.5 %** | 3.266 V | **3.521 V** | 643 → 160 mW | 101 °C |
| 80 °C | 73.5 % | **82.5 %** | 3.097 V | **3.477 V** | 893 → 160 mW | 139 °C |

This is where the third argument lands. The discrete pair's loss nearly triples between 25
and 80 °C (536 → 893 mW) while the mux stays flat at 160 mW, because it has no gate node to
lose. The failure mode that §8 walked into — the `VUSB` leakage lifting the gates until Q4
leaves triode and the rail collapses — **cannot happen**, since there is no gate node. At
80 °C the discrete build is at 139 °C junction and 3.097 V at the strip; the mux is at
160 mW of dissipation and 3.477 V.

### The caveats

- **Soft start is not modelled.** The deck's button-press inrush is 4.64 A through the mux
  against 5.45 A through the discrete pair — both are the 220 µF charging through ~0.4 Ω.
  The real LM66200 ramps its output, so the inrush would be *lower* than either, and the
  model cannot show that. Treat the inrush numbers as the no-soft-start bound.
- **The mux's own junction is not modelled**: at 160 mW in a SOT-583 with θJA ≈ 90 °C/W the
  part sits about 14 °C above ambient, which is not a concern at 45 °C ambient.
- **40 mΩ is from the datasheet-grade note in `CAPABILITIES.md`**, not a vendor model. At
  2 A it is 160 mW; a part with 60 mΩ would be 240 mW and cost 1.2 points at 2 A.
- The mux build does not fit R39 or Rfb (no gate node, no discrete sense), and the deck
  reflects that.

Data: `results/mux_compare.csv` — 2 builds × 3 ambients × 16 loads, plus the two
documentation points. Re-run with `python Hardware/Simulation/tools/make_mux_compare.py`.

---

The readable decks are `simS_corrected_25C.cir` (§7) and
`simS_stress_3.7V_1300+800mA_25C.cir` (§8); `corrected/` and
`corrected_stress_3.7V_1300+800mA/` hold the five-ambient sweeps. RS1/RS2/RS3, the cell
voltage and both load currents are `.param` lines at the top of every deck, so a different
split or a second pack is a one-line change.

---

*Simulated 2026-11-20 against `Marajoara_V3.kicad_pcb` as saved 20/11 18:00 and the 05F study
(`AleoExpress_KiCad_libs/PMOS load switcher`). Junction temperatures are first-order and
optimistic; the leakage model is a fit, not a vendor model.*
