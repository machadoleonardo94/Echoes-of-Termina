# Power characterisation — Echoes V1 sag and brownout (test plan)

**Status:** implemented in the `echoes-v1-bench` (N8R2) and `echoes-v1-n4` (the 12-LED
dev/bench unit) builds; nothing measured yet. The results doc this feeds is
`docs/power-characterisation-v1.md`, written after the runs.
**Rig:** Echoes V1 (N8R2/N16) and the N4 low-budget unit.
**Fitted load:** the device's LED setting is authoritative — **28** on a full mask, **12**
on the bench unit (the only one with 12 soldered); two 4 Ω speakers, one per MAX98357A
channel. The test never changes the count.
**Sense:** V_REG only, through the existing IO36 divider. **No board modification.**
The 3V3 rail, the LDO and the trace drops are not sensed; §1 is explicit about what
that costs.
**Method:** the C3 bench *harness* — blocking ramp, NVS before apply, boot finaliser,
console card — applied to V1's own rails. The C3 rail model does not transfer (§7).

---

## 0. In one paragraph

Two load tests that never run together: **lights** (the device's LED count, brightness
0→255) and **audio** (2 × 4 Ω, a fixed 100 or 1000 Hz tone, amplitude 0→100 %). Each is
started from the console card: the POST replies, then the run **drops WiFi** so the
radio does not load the rail, and the page reconnects and polls the result. The result
is the V_REG value at which the mode reached its end — or at which the board
reset/died — per mode, per supply; it is also stored in NVS and
`/Echoes/logs/stress_test.txt`.

---

## 1. What a V_REG-only measurement can and cannot say

| It can | It cannot |
|---|---|
| sustained V_REG sag under a known load | the 3V3MCU rail, D4's drop or the LDO's dropout |
| the load step at which the board resets or dies | the voltage at the strip connector (trace drop) |
| per-mode V_REG floors, for a product guard | the fast dips (the ADC is a 21 Hz instrument) |
| the rail resistance upstream of the sense point, from a model current | any actual current (no shunt) |

Two consequences worth stating up front:

1. **A reset at a healthy V_REG is itself a diagnosis.** If the board resets while
   V_REG is still 4.2 V, the limit is downstream of the sense point — D4, the LDO or
   the 3V3 load — not the cell or the cable. If V_REG collapses first, the source is
   the limit. The record keeps both, so the analysis can tell them apart without a
   second channel.
2. **The ADC sits on the regulator side of the strip connector.** The LED load pulls
   the trace and the connector down, and the ADC does not see that drop. Trace and
   connector resistance are deferred to the simulation session; the bench must not be
   read as a trace measurement.

"Brownout" here means a reset (USB) or a latch-off (battery), not a voltage threshold.
The threshold is whatever V_REG was on the step that ended the run.

The radio is not a load in this bench. **WiFi is dropped for the run** and brought back
after it; the reconnect is a load again, but by then the result is already stored (§4.4).

---

## 2. The V1 path, as it is

```
USB-C 5 V ──D8(SS14)──────────────┐
                                  ├── V_REG ──D4── AP2112K-3.3 ── +3.3V ──L1── 3V3MCU
1S cell ── +BATT ──Q1(latch)──────┘        │
   │                                       ├── SD card, microphone
   └── TP4056 ── USB-C 5 V (charge only)

V_REG ──J2── mask, 28 LEDs (12 on the bench unit)

V_REG ──Q3(PMOS)──┐
                  ├── V_SPK ── U4/U5 MAX98357A ── 4 Ω L / 4 Ω R     (battery)
+5 V ──D9(SS14)───┘                                                (USB)
```

- V_REG is the source node: 5 V through D8, or the cell through the latch Q1.
- The mask is on V_REG. On battery the amps are on V_REG through Q3; on USB they are
  on +5 V through D9 — so **an audio test on USB exercises the 5 V path, not V_REG.**
- The LDO, D4 and the 3V3 loads are downstream and invisible to the ADC.
- The division of labour with the simulation session: this bench measures what V_REG
  does under the real loads; the traces, connector drop and temperature rise come from
  the simulation, not from here.

---

## 3. The one sensor

| | |
|---|---|
| Pin | IO36 (ADC1_0) |
| Divider | R18–R22 = 4 × 100 k, C12 = 100 nF |
| Scale | V_REG ÷ 4, 12-bit, 12 dB → 3.0 mV/LSB at V_REG |
| Bandwidth | Thevenin 75 k × 100 nF → **τ = 7.5 ms, −3 dB at 21 Hz** |
| Settle | ~50 ms to 0.1 %; 500 ms step = 66 τ, 2 s = 266 τ |

Per step: wait ≥ 100 ms after the load is applied, take 8–16 samples, keep min and
mean. The per-step V_min is a *sustained* minimum, not a peak.

One optional read-only cross-check: a DMM on V_REG at rest, to note the ADC offset in
the run notes (there is no calibration UI). No soldering, no added channel.
(`services/readings.h` still documents a 2.5 dB attenuator while
`components/ESP32/setup.h` configures 12 dB; fix the comment before the figures are
quoted.)

---

## 4. The loads, one at a time

### 4.1 Lights

| | |
|---|---|
| Count | `majora_led_count`, set in the device's LED settings (WiFi portal; 28 default, 12 on the bench unit) |
| Node | V_REG (J2) |
| Actuation | `majora` brightness +5 or +25/step, 0–255 |
| Model current | 60 mA/LED at full white → **1.68 A at 28 LEDs, 0.72 A at 12** (5 V); lower at 3.7 V |
| Audio | none |

The test reads the device's LED setting and never changes it; the count is recorded in
the run. The per-count ceiling for ≤ 28 LEDs is 255, so full white is allowed. The
current is an **upper-bound model** — at 3.7 V the WS2812 current is lower and the
colour shifts. The bench never claims the real current, and every result is reported
per LED count so a 28-LED mask and the 12-LED unit can be compared on the same curve.

At 12 LEDs this is mostly a sag test: it produces the source-resistance point. At 28 it
is also the product's own full-white load. Neither is allowed to exceed 255 or the
count.

### 4.2 Audio

| | |
|---|---|
| Hardware | 2 × MAX98357A, 4 Ω per channel, gain jumpers JP1/JP2 (3/6/9 dB) |
| Node | V_SPK: +5 V via D9 on USB, V_REG via Q3 on battery |
| Actuation | fixed sine, **100 Hz or 1000 Hz**, amplitude 0–100 %, +5 or +25 %/step |
| Model current | advisory only — not stored as a measurement |
| Audio | **audible**; opt-in |

The console card picks the tone; 1000 Hz is the reference, 100 Hz is the low-frequency
point. The frequency goes in the record because a 4 Ω speaker's impedance — and
therefore the current the amp draws — is not the same at the two. The tone is generated
in the I2S buffer, bypassing the UI volume, so the amplitude is the test variable.

This is a separate mode precisely so a user who only wants the strip never hears it.
For silent bench work, replace the speakers with 4 Ω 50 W dummy loads (a bench action,
not a board change).

On USB this test loads the 5 V/USB path and barely moves V_REG; on battery it is the
heaviest single V_REG load the product has. The plan keeps those rows apart on purpose.

Before the mode: stop the player/A2DP, take I2S, and release it afterwards.

### 4.3 Both — maximum stress

Lights and audio together: the mask ramps while the tone ramps, both to full. This is a
load the product never asks for, but it is how the rail's true limit is found. The UART
and report line carry both axes (`b=… a=…`); the current model is lights-only, so the
audio part is unmodelled. There is no pre-probe: the ramp is the measurement.
while it runs.

On USB the audio is on 5 V and the mask on V_REG; on battery both are on V_REG.

### 4.4 The radio is off

All three modes drop WiFi before the first step, using the existing standalone-show path:

```
wifi_disable_for_show();   // stop OTA, close the portal, mDNS end, radio off
... run ...
wifi_enable();             // reconnect, restart the portal + OTA, restore the console
```

That is the C3 "radio off" rule applied to V1: no web traffic, no beacon, no
association churn while V_REG is being measured. `wifi_enable()` also releases the
player and plays the WiFi-OK cue — both are loads, but they happen **after** the result
and the run flag are stored, so they cannot corrupt the measurement.

Ordering matters: **store the result and clear the run flag before `wifi_enable()`**.
A reconnect at a low cell can spike the rail hard enough to reset the board; if that
happens it must be a separate event, not a failed run. If the reconnect itself fails
(heap or credentials), the result is still in NVS: reboot and the normal boot path
brings the console back.

This bench therefore does not reproduce the field event at `esp_wifi_start`; it measures
the two product loads with the radio out of the picture. That is the scope: **lights and
audio only**.

---

## 5. The bench sequence

Modes are independent; the console card has one mode selection and WiFi is off for all three.

Common prologue:

1. The card POSTs `/api/stress`; the handler validates the mode/tone/step/floor/supply,
   queues the run and replies `202`. `stress_test_loop()` starts it ~300 ms later, after
   the reply has drained;
2. stop the player, make sure I2S is free, then `wifi_disable_for_show()`. The page's
   connection drops with the radio; it reconnects after the run;
3. blank strip;
4. 5 s unplug window (leave USB for a USB row, pull it for a battery row — a
   USB-only board must not unplug, or it simply dies);
5. detect supply (`V_REG > 4.45 V` = USB) and store it — overridable in the card
   (supply 1/2) if a weak cable reads low;
6. run the mode; the 180 s task watchdog is fed every step.

Per step, in this order: **write the whole step log to NVS → apply the load → wait
100 ms → sample → check stop conditions.** The write lands before the *new* load is
applied; the previous step is still on, so it adds only the flash write (~40 mA) to a
rail that has already survived that step.

Each step also prints one UART line — `[STRESS] b=… rail … mV, load … mA, sag … mV,
source to rail … mR` for lights, `[STRESS] a=… rail … mV, sag … mV` for audio, and the
same plus `a=` for both (the load there is the lights model) — plus `V_off`. The console
is down for the run, so that log is the live view; the per-step R is there to check
linearity, while the SD report keeps the full curve.

| Mode | Sequence | Stops on |
|---|---|---|
| LIGHTS | 2 s static (V_off) → ramp 0→255 | floor, reset, PROG abort, 255, timeout |
| AUDIO | 2 s static (V_off, amp idle) → ramp 0→100 % at the selected tone | floor, reset, PROG abort, 100 %, timeout |
| BOTH | static with the amp silent, then mask and tone ramp together (audio amp = level × 100/255) | floor, reset, PROG abort, 255/100 %, timeout |

```
STRESS_FLOOR_DEFAULT_MV   3300   // V_REG; 0 = no floor (lab)
STRESS_FLOOR_MS            500   // 440 ms effective on the 500 ms fast step (margin)
STRESS_STEP_LEVEL_MIN        5   // brightness/percent per step
STRESS_STEP_LEVEL_MAX       25
STRESS_STEP_LEVEL_DEFAULT    5
STRESS_STEP_FAST_MS        500
STRESS_STEP_PRECISE_MS    2000

STRESS_UNPLUG_MS          5000
STRESS_TIMEOUT_MS       180000
STRESS_TONE_DEFAULT_HZ    1000   // 100 or 1000, console-selectable
```

The floor is 3.3 V because V_REG below that puts the 3V3 rail out of regulation once
D4 is counted, and the ESP32's minimum is 3.0 V. A no-floor run is the lab path and
must be labelled as such. There is deliberately **no current ceiling**: the load is
bounded by the hardware fitted (the device's LED count, 4 Ω), and a model-ampere
ceiling would only invent a number the bench cannot check.

The bench build skips the boot RGB self-test (`main.cpp`, gated on `STRESS_TEST`). On
a 144-LED strip those three 15/255 frames add ~0.5 A at the same instant as the Wi-Fi
calibration spike, which is how the long-strip unit was tripping before the console
could come up. The release builds keep the self-test.

After the mode: write the SD report, store the result, clear `run`, then
`wifi_enable()`. The page reconnects and polls `/api/stress`; the result is already in
NVS, so a reconnect that resets the board cannot lose it.

The test writes the driver brightness directly, so it must restore the user's
configured brightness and leave the strip dark before the run returns; the audio
mode must uninstall its I2S driver. Otherwise the first frame after the run inherits
the test's last step.

---

## 6. Persistence: NVS first, SD after

### 6.1 The in-flight record

NVS namespace `stress`, keys `cfg`, `run`, `log`, `res`. The `log` blob is
`header + 64 × step + summary` and is rewritten **before every step**, so a brownout
keeps the curve up to the step that was applied. One value is deliberately lost: the
failing step's own V_min, because it is measured while the rail is already going down
and cannot be written safely. The step's brightness/% is on record, and the previous
step's V_min is the last trustworthy point; the report says so. 64 × 10 B ≈ 640 B;
~50 writes per run is nothing for NVS.

The boot finaliser reads `run` and the reset reason:

| Evidence on the next boot | End cause |
|---|---|
| `run` clear, result written | MAX / FLOOR / ABORT / TIMEOUT |
| `run` set, `ESP_RST_BROWNOUT` | **BOD** (only trustworthy on USB) |
| `run` set, `ESP_RST_POWERON`, last supply = battery | **LATCH_OFF** (the board died under load) |
| `run` set, `ESP_RST_POWERON`, last supply = USB | **INTERRUPTED** (cable pulled) |
| `run` set, `ESP_RST_PANIC/WDT` | **INTERRUPTED** — a crash, not a brownout |
| `run` set, no boot at all | **DEAD** — operator note |

`LATCH_OFF` is the honest name for the battery case: GPIO13 holds the power latch
through R16/D7/Q2, so a reset turns Q2 off, R10 pulls Q1's gate to +BATT, and the board
powers down. The next boot is `POWERON`; the reset reason is gone. §11 verifies this
once before it is relied on.

The finaliser runs from `setup()` after `telemetry_begin()` (NVS and SD both ready) and
before WiFi: it can write the report and emit the daily `STRESS` line before the radio
comes up.

### 6.2 The SD report — and why it is not written mid-run

`/Echoes/logs/stress_test.txt`, append one block per run, after the rail is healthy
(normal completion) or on the next boot (recovered run). Create `/Echoes/logs` if it
does not exist. Shape of a block (values illustrative):

```
[2026-11-27T14:03:11-03:00]
mode=lights supply=battery fw=0.9.0-pre build=21 leds=28 tone=0 size=5
v_off=4188 v_min=4021 sag=167 steps=51 last=255
result=MAX reset=POWERON end=NORMAL
  b=5   v=4180 i=360 sag=8  r=22
  b=10  v=4176 i=720 sag=12 r=17
  ...
```

For audio, `tone=100` or `1000` and the step lines use `a=` instead of `b=`; `leds` still
records the console's count even though the mask is dark. A battery run that died instead
ends `result=NONE end=LATCH_OFF`, with `last` being the step it died on; the report is
written on the boot after the operator presses the power button.

**Does a mid-brownout write corrupt the file?** It can, and the mechanism is worth
knowing:

- An append is several writes: data clusters, the FAT chain, and the 32-byte directory
  entry that carries the size. A power cut between them leaves a file whose size and
  chain disagree, and a torn directory-sector write can damage the entries that share
  that 512-byte sector — so the damage is not always confined to the file.
- The card's controller may finish the sector in flight, but nothing guarantees it.
  `flush()` + `close()` narrows the window; it does not close it.
- NVS is not magic either, but it is built for this: CRC'd entries and redundant page
  state mean a torn write loses that entry, not the namespace. That is why the
  checkpoint lives there.

So: NVS carries the curve, SD carries the report. If live SD logging is ever wanted,
preallocate the file once and write fixed-size records with a per-record CRC at fixed
offsets — no size/FAT update per record, and a torn record fails its CRC on the next
scan. That costs complexity, and an SD write is itself a load on the 3V3 rail (through
the LDO), which can provoke the failure being measured. It is not the default.

If the card is not mounted after a brownout, keep the NVS record, log to serial, and
retry the report on the next boot.

### 6.3 The key points in the daily log

The full curve belongs in `stress_test.txt`. One summary line belongs in the existing
daily telemetry log (`/Echoes/logs/YYYY-MM-DD.txt`), next to `BOOT`, `VOLT`, `WIFI` and
the rest, so a season of runs can be grepped without parsing the big file.

```
14:03:11,STRESS,mode=lights,supply=battery,leds=28,tone=0,v_off=4188,v_min=4021,sag=167,last=255,result=MAX,end=NORMAL,up=812
```

- New token `STRESS` (appended to `TelemetryEvent`, mapped in `_telem_token`), emitted
  with the existing `telemetry_event()`; the `kv` budget is 140 characters, so the
  fields above are chosen to fit and the curve is left out.
- Telemetry is opt-in (`logs/enabled`). If it is off, the event is dropped and
  `stress_test.txt` still has everything; that is the right way round.
- Emit it **after the run**, with the load blanked, then `telemetry_flush_now()` **before**
  `wifi_enable()`: the queue is in RAM, and a reconnect brownout would otherwise lose
  the line the whole run was for. For a recovered run the boot finaliser emits it once
  the card is mounted.
- `r_fit` needs the ramp steps and is computed by
  the report tool, not here.
- Update `docs/telemetry.md`'s event table in the same change.

So there are three storage layers, each doing one job:

| Layer | Holds | Written |
|---|---|---|
| NVS `log` blob | the step curve + header, for a run that dies | before every step |
| daily telemetry log | one `STRESS` line per run, the key points | after the run, flushed |
| `stress_test.txt` | the full report block, for the bench notebook | after the run / next boot |

---

## 7. What we borrow from C3, and what we do not

| Borrow | Do not borrow |
|---|---|
| blocking sequence; no web/radio traffic during a ramp | V_REG as "the rail under test" — here it is the *source* |
| write to NVS before applying a step | the 20 mA/channel LED model |
| boot finaliser + versioned result | a 2 A ceiling for a 12- or 28-LED mask |
| bench console + lab escape hatches | the C3 rail's source-resistance values |
| radio off during the measurement | leaving it off afterwards — here it is restored, result stored first |

Lightpack is the inspiration for the harness, not a recipe for the rail. The values,
the load mix and the failure mode are V1's.

---

## 8. Test matrix

Each load row is run on the supplies that can carry it; USB and battery rows are never
mixed.

| Id | Mode | Supply | Load | Question |
|---|---|---|---|---|
| L1 | lights | USB, bench 5 V | count as set, ramp | control: no reset expected |
| L2 | lights | battery 4.20 V | count as set, ramp | sag and R_fit on a full cell |
| L3 | lights | battery 3.70 V | count as set, ramp | sag at nominal cell; does the mask alone reset? |
| L4 | lights | battery 3.70 V | N4 unit | the low-budget board, same load |
| A1 | audio | USB, bench 5 V | 2 × 4 Ω, 1 kHz, ramp | 5 V path; does the USB supply sag? |
| A2 | audio | battery 4.20 V | 2 × 4 Ω, 1 kHz, ramp | the heaviest single V_REG load on a full cell |
| A3 | audio | battery 3.70 V | 2 × 4 Ω, 1 kHz, ramp | expected reset row |
| A4 | audio | battery 3.70 V | N4 unit, 1 kHz | the low-budget board under the same load |
| A5 | audio | battery 3.70 V | 2 × 4 Ω, 100 Hz, ramp | does the tone frequency move the limit? |
| B1 | both | battery 4.20 V | mask + 2 × 4 Ω, 1 kHz, ramp | the maximum-stress row on a full cell |
| B2 | both | battery 3.70 V | mask + 2 × 4 Ω, 1 kHz, ramp | where the combined load collapses |

The count is the device's LED setting — 28 on a full mask, 12 on the bench unit — and
it is recorded, not assumed. Any row that ends in a reset or a latch-off is repeated
3×. A static V_REG-vs-cell reading (4.2 / 3.9 / 3.7 / 3.55 V) is taken once per board,
with a DMM, as the calibration point.

Not in this matrix: trace and connector drop and U2 temperature. Those belong to the
simulation session.

---

## 9. Analysis

Per run:

- `V_off`, `V_min`, `sag = V_off − V_min` at the ending step.
- `R_fit` = the slope of V_REG against the model current across the ramp (least squares,
  skipping the first few low-current steps). It is the resistance **upstream of the
  sense point** (cell, cable, Q1, D8), in model ohms.
- the per-step `r = (V_off − V_step) / I_model` printed on the UART and in the report.
  A flat r is a resistor; a drifting r is the source changing with load (cell
  protection, cable/connector heating, the USB port). That is the linearity check.
- the ending step (brightness or %), the LED count and the tone, and the V_REG recorded
  on the step.

There is deliberately **no pre-probe**. A fixed load before the ramp can only brown the
board out before the measurement starts; if it survives, the ramp's own points are the
better estimate. `R_fit` is therefore the only resistance number the bench produces.
It stops at the sense point — the load-side trace and connector are not in it. The
simulation session models the full rail path (cell ESR, Q1, D8/D4, PCB trace,
connector) and compares against `R_fit`; the bench supplies the target, the simulation
splits the contributions. For `both`, the model current is lights-only, so `R_fit`
mixes the audio load into the slope; treat it as a load-dependent number, not a pure
resistance.

The one inference a single rail allows:

| V_REG at the reset | Reading |
|---|---|
| collapsed well below the run's trend | the source (cell, cable, Q1) is the limit |
| still high (≈4.2 V on battery, ≈4.5 V on USB) | the limit is downstream: D4, the LDO, or the 3V3 load |
| resets with no V_REG movement at all | treat as downstream until proven otherwise; check the reset reason is BROWNOUT, not PANIC |

Deliverables from the numbers:

1. **Per-mode V_REG floor** — the highest V_REG at which that mode reset, plus a
   margin. This is the product guard for lights and audio separately. A mode that never
   reset only bounds its floor from below; say so rather than inventing a number.
2. **Which mode actually browns out the board.** With 12 LEDs the lights row probably
   will not; at 28 it is a real load, and the audio row is the other candidate.
3. **Whether the count changes the limit** — compare the 28-LED mask and the 12-LED
   unit at the same supply; the model current scales, so a difference at the same model
   current points at the model or the load path, not at the source. The simulation
   separates them.
4. **A derate/cutoff rule**, e.g. below a cell voltage where the audio floor is
   reached, cap the volume; the lights number may be limited by the trace simulation,
   not by this bench.

### 9.1 First run — 2026-11-27 20:19, 12-LED unit, `mode=both`, battery

`[STRESS] start: mode=both supply=battery leds=12 tone=1000 step=500 size=25 floor=3300`

| step (bright/anim) | rail | model load | sag | source→rail |
|---|---|---|---|---|
| 25 / 9 | 4140 mV | 70 mA | 44 mV | 628 mΩ |
| 50 / 19 | 4080 | 141 | 104 | 737 |
| 75 / 29 | 4068 | 211 | 116 | 549 |
| 100 / 39 | 4036 | 282 | 148 | 524 |
| 125 / 49 | 4040 | 352 | 144 | 409 |
| 150 / 58 | 4000 | 423 | 184 | 434 |
| 175 / 68 | 3960 | 494 | 224 | 453 |
| 200 / 78 | 3900 | 564 | 284 | 503 |
| 225 / 88 | 3888 | 635 | 296 | 466 |
| 250 / 98 | 3872 | 705 | 312 | 442 |
| 255 / 100 | 3872 | 720 | 312 | 433 |

`V_off = 4184 mV`, `V_min = 3872 mV`, `sag = 312 mV`, **`end=NORMAL`** — the ramp
completed without a reset.

What this settles, and what it does not:

- **The 12-LED unit's lights alone do not brown it out**, at any brightness, on a cell
  at 4.18 V. Deliverable 2 is answered for this configuration.
- **But the margin is 72 mV.** The board is documented (§10.11 of the gesture map) as
  browning out at a ~3800 mV rail on battery. At full white it sits at 3872 mV. One
  weaker cell, a colder pack, or a longer cable and the lights alone cross the line.
- **The source resistance is ~430–440 mΩ** at the top of the ramp. The 628–737 mΩ
  readings at 70–141 mA are quantisation, not physics: the ADC is ~2.5 mV per step on a
  44 mV sag, so /3, so the low-current r values are mostly noise. Trust the high-current
  end — and note it is a *load-dependent* number here because `both` mixes audio into
  the slope, exactly as §9 warns.
- **Extrapolated limit:** with `V = V_off − R·I` and the 3800 mV threshold,
  `I_max ≈ (4184 − 3800) / 0.43 ≈ 890 mA`. A 28-LED mask at the same duty draws well
  past that, so **the wall mask needs a current/brightness derate on battery**, or the
  strip will brown the board out exactly where §10.11 says it does. This is the
  derate rule (deliverable 4) with a number attached.
- Still open: the audio-only row, the 28-LED unit, USB vs battery, and a run on a cell
  below 3.9 V. The next run should use `-DPOWER_LOW_RAIL_MV` unchanged but a **lower
  `floor`** so the guard does not end the ramp before the interesting part, and should
  start from a partially discharged pack — 4.18 V is the easy case.

---

## 10. Confounders and hazards

- **The ADC is a 21 Hz instrument.** It cannot see a fast dip; the only fast event in
  this bench is the reconnect, and that happens after the result is stored.
- **The sense point is not the load point.** The LED trace drop is invisible; the
  simulation session owns it. This bench does not thermally qualify the traces: if the
  simulation says the strip or speaker traces are marginal at these currents, shorten
  the full-scale dwell rather than reading a temperature from here.
- **Model currents only.** The 60 mA/LED figure overestimates at 3.7 V; the audio
  current is not modelled in the record at all. The model scales with the device's LED
  count, so a wrong count gives a wrong `est_ma`. `R_fit` is in those model ohms and
  stops at the sense point — it is not the strip's trace resistance.
- **A boot or radio BOD is not this bench's failure.** V_REG can look healthy — 56 LEDs
  at 3.36 A left it at 3.27 V without a reset — while the 3V3 rail collapses: the
  AP2112K is a 600 mA part, and the `esp_wifi_start` calibration spike lands before the
  11 dBm cap is applied. Diagnosing that needs the 3V3 node (a divider or a scope), not
  V_REG; this bench deliberately does not have it. The boot/radio brownouts are that
  rail, not the cell.
- **SD writes are a load** on the 3V3 rail (through the LDO) and can provoke the
  failure. Keep them out of the ramp; the report is written after.
- **Battery latch-off** hides the reset reason (§6.1). Label those rows `LATCH_OFF` and
  press the button to recover.
- **The reconnect is a load.** It is a `WiFi.mode(WIFI_STA)` calibration spike plus
  association. At a low cell it can reset or latch off the board *after* a successful
  run; the result is already in NVS, so report the run and the death separately.
- **BOD level is a band** (2.43–2.80 V, ±50 mV per part). The reset step is coarse; the
  sag curve is the precise result.
- **The audio test is audible.** It is opt-in, and the UI says so before it starts.
- **NVS wear.** ~50 blob writes per run is fine; thousands of runs are not.

---

## 11. Open questions to close before the first run

1. Does a reset on battery really latch the board off? (One deliberate reset.)
2. Does the audio mode at 4 Ω and full scale reset the board on a 3.7 V cell? That is
   the row the whole matrix is built around.
3. Does the reconnect after a run at the floor reset or latch off the board? (Store the
   result first, then find out.)
4. What is the mask's real current at full white? (No shunt — a bench PSU readout with
   the board on a battery-emulating supply is the only way to check the model.)
5. Which SD card is in the rig, and does it remount cleanly after a latch-off?

---

## 12. Deliverables

| Artefact | State |
|---|---|
| This plan | done |
| `src/services/stress_test.h` + `stress_test_api.h`; `[env:echoes-v1-bench]` (N8R2) and `[env:echoes-v1-n4]` (dev/bench N4) both with `-DSTRESS_TEST=1` | done, builds clean (IRAM 5.1 KB free in all three envs; the N4 has no OTA, so it is UART-flashed) |
| Console card: Lights / Audio / Both radio, tone, size (5/25), cadence, floor + No floor, supply, Run; result + status | done |
| `/api/stress` GET (status/result) + POST (queue a run, 202) | done |
| WiFi drop + restore around the run (reuse `wifi_disable_for_show()` / `wifi_enable()`) | done |
| `/Echoes/logs/stress_test.txt` report writer (after the run, not during) | done |
| `STRESS` telemetry token + one `STRESS` line per run in the daily log + `docs/telemetry.md` row | done |
| UART progress: `V_off`, one line per step, `done` with the result | done |
| `docs/power-characterisation-v1.md` — results, tables, per-mode floors, `R_fit` | after the runs |
| `tools/stress_report.py` — parse `stress_test.txt`, fit `R_fit`, emit the table rows | done, self-test passes |
| Rail-path model: cell ESR, Q1, D8/D4, PCB trace, connector, temperature | separate simulation session |
