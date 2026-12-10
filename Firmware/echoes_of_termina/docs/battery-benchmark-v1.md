# Battery benchmark — Echoes V1: expected playtime and idle time

> **Status:** current · verified 2026-12-10 · owner firmware

Source: the four files in `Tools/Bench/Collected logs/` — `2026-12-08.txt`,
`2026-12-09.txt`, `2026-12-10.txt` and `stress_test.txt` (1,623 daily records and
4 bench runs, 2026-12-08 10:25 → 12-10 18:07, 55 h 41 m). Chart:
`diagrams/battery-benchmark-v1.png`. Corpus totals reproduce with
`python Tools/Bench/battery_report.py <files>`; the projection is the arithmetic
in §2.

![Echoes V1 — discharge, standby and charge](diagrams/battery-benchmark-v1.png)

## The numbers

| | |
|---|---|
| **Expected playtime, full charge** | **≈ 30 h** (29–32 h) of local audio, radio off, mask dark |
| **Expected idle time, full charge** | **≈ 3 weeks** (20–32 days) in standby to the 3300 mV cutoff |
| Measured basis | 11 h 05 m playback, 3.764 → 3.572 V, 35.3 soc points, radio off after 14:30 |
| Cell | 2 × 18650, 1S2P; 4.20 V full, 3550 mV playback floor, 3300 mV cutoff |
| Corpus | 1,623 records, 31 runs, 30 boots, 475 `VOLT`, **0 `DROP`** |
| Confidence | playtime: medium (no full-charge discharge exists yet) · idle: low (flat within ADC noise) |

Both numbers are projections. There is no full-charge-to-empty discharge in the
corpus — the bench run that would produce one ([playback-runtime-plan.md](playback-runtime-plan.md)
§7: charge idle, rest, play one playlist untouched) has not been run in that form
— so playtime is measured across one band and extrapolated to the rest, and idle
is bounded rather than measured.

## 1. What the corpus is

| file | records | span | what it is |
|---|---|---|---|
| `2026-12-08.txt` | 565 | 10:25 → 23:58 | bench day: 2 `STRESS` runs, charging, playback on USB; **1 `BROWNOUT` boot** (10:25, 3.42 V) |
| `2026-12-09.txt` | 809 | 00:02 → 23:59 | post-charge standby, a 13-boot bench session, then the 11 h 05 m playback run |
| `2026-12-10.txt` | 249 | 00:29 → 18:07 | floor-trip tail, 7 h standby, charge back to 4.23 V; 2 `STRESS` runs |
| `stress_test.txt` | 4 runs | 12-08 → 12-10 | lights ramp, USB and battery |

Totals: on 51 h 31 m, light sleep 31 h 06 m, off 4 h 10 m. Playback **29 h 49 m**
in 169 sessions (167 closed, 2 cut by a reboot, 55 s) — 14 h 09 m on 12-08, 11 h 40 m
on 12-09, 3 h 59 m on 12-10. 23 alarm rings, 4 h 01 m of radio up. Core temp
53–81 °C. Boots: 27 `POWERON`, 2 `SW`, 1 `BROWNOUT`.

The single `BROWNOUT` is the 12-08 morning boot at 3.42–3.49 V on a GPIO wake —
the event the 3550 mV floor was added for. It is not part of a discharge; the
corpus's long run ends cleanly on the floor guard.

## 2. Playtime

### The one clean discharge

12-09 13:56:16 → 12-10 01:01:42, **11 h 05 m 26 s**, 64 tracks, local files. The
radio is up for only 13 m 51 s of it (25 s + 7 m 45 s + 5 m 41 s of console
windows); after 14:30 the player had cut WiFi and keeps the decoder and the strip.

The track-boundary samples run **3.764 V → 3.572 V**. The floor guard tripped at
01:01:42 on **3.536 V loaded**, above the 3300 mV cutoff: the cell was not empty,
the rail was at its limit. (The same cell idled 7 h 57 m afterwards and moved
8 mV net, which is why the floor is a rail limit and not a capacity limit.)

Fit on the 2-minute samples:

| sample set | slope | R² | n |
|---|---|---|---|
| mid-track only (`at=` absent) | **−17.1 mV/h** | 0.96 | 26 |
| every sample, boundary included | **−18.7 mV/h** | 0.90 | 92 |

Both figures match the [12-09 report](battery-12-09-12-10.md), so this is the
same measurement, not a new one.

### The projection

The only charge-accounting model the firmware has is its own `soc` gauge
([battery-run-2026-12-08-findings.md](battery-run-2026-12-08-findings.md) §3.5),
and it is what the `soc=` fields in these logs carry:

| mV | soc |
|---|---|
| ≥ 4150 | 100 |
| 4000–4150 | 90 → 100 |
| 3600–4000 | 5 → 90 (0.2125 %/mV) |
| 3300–3600 | 0 → 5 (0.0167 %/mV) |

The run therefore consumed `soc(3764) − soc(3572)` = 39.9 − 4.5 = **35.3 points
in 11.09 h**, i.e. **3.18 points/h**. The full window is
`soc(4200) − soc(3550)` = 100 − 4.2 = **95.8 points**, so

```
expected playtime = 95.8 / 3.18 = 30.1 h
```

The capacity cancels: points/h is a fraction of whatever the pack holds, so this
does not assume a mAh figure for the 1S2P pack. (For scale, if the pack is 4 Ah
the implied draw is ~127 mA at 3.7 V.)

### What moves the number

| sensitivity | effect |
|---|---|
| The 4.00–4.20 V band is the gauge's *tentative* segment (10 points assumed) | 8 points → 29.4 h; 15 points → 31.6 h |
| The 13 m 51 s of radio-up inside the run | excluding it lowers the rate to 3.0 points/h → **31.9 h** |
| The last 30 mV crosses into the 3300–3600 band, whose 0.0167 %/mV is a display calibration, not physics | the projection stops at 3550 mV, so this contributes < 1 point |

Working figure **30 h**, honest range 29–32 h. The measured half of it is solid;
the ~19 h above 3.764 V is an extrapolation along the gauge's own top band.

### The mask is not in that number

The 11 h run drew roughly 127 mA average (on a 4 Ah pack), which is audio with the
strip dark or dim. A lit mask is a different load: the 12-08 battery `STRESS` run
took 12 LEDs from 4.014 V to 3.849 V at full white (720 mA model current, 165 mV
sag), so a full-white strip would dominate the budget and cut hours off it.
Playback telemetry does not record LED brightness, so **30 h is the audio-only
figure** — do not quote it as "playtime with the show on".

## 3. Idle

### What the corpus can say

After the floor trip the unit slept **7 h 03 m** (01:29:10 → 08:31:09) and moved
**3608 → 3616 mV**, net **+8 mV**. The fit is −0.91 mV/h with R² 0.14: the samples
bounce ±8 mV over a 2-minute cadence, so this segment is flat to within the ADC.
It bounds the standby drain at about 2 mV/h and cannot measure it.

The 12-09 overnight segment (4028 → 3980 mV, −7.25 mV/h, R² 0.73) looks like a
better measurement but is not one: it is the cell relaxing after the charge, the
same effect [battery-24h-2026-12-02.md](battery-24h-2026-12-02.md) §3 identifies.
Taking it at face value would predict an idle time of ~4 days.

### The estimate

Outside this corpus, the one clean standby day in the project's record is 12-04:
**3612 → 3576 mV over 24 h, −1.5 mV/h** ([battery-run-2026-12-08-findings.md](battery-run-2026-12-08-findings.md)
§2). Paired with the corpus's −0.9 mV/h:

| leg | voltage | at 0.9–1.5 mV/h |
|---|---|---|
| full → playback floor | 4200 → 3550 mV | 430–720 h |
| floor → cutoff (12-05: 3576 → 3284 mV, 49 h) | 3550 → 3300 mV | ~49 h |
| **total** | | **480–770 h = 20–32 days** |

Against a 4 Ah pack that is roughly 5–8 mA average — the right order for light
sleep on a 10 s timer with the card and the strip still powered. Working figure
**3 weeks**.

Two things bound it more than the arithmetic:

- **The strip is cleared, not unpowered.** J2 sits on V_REG
  ([power-characterisation-v1-plan.md](power-characterisation-v1-plan.md) §2), so
  the WS2812 quiescent draw is in the standby current and scales with LED count.
  This benchmark is the 12-LED unit; a 28-LED mask should be expected to idle
  shorter, and nothing here measures by how much.
- **No coulomb counter.** [power-saving.md](power-saving.md) §6 says the current
  figures are still targets. The mV/h method is all this hardware can do, and it
  is why idle is a range and playtime is not.

## 4. Caveats

- **One unit, one configuration.** 12 LEDs on the bench board (`leds=12` in all
  four `STRESS` runs), 2 × 4 Ω speakers, volume 6, `build=64` throughout. A
  28-LED mask, a brighter show or a different volume is a different benchmark.
- **No full-charge discharge.** The corpus starts its long run at soc 40 % and
  ends 12-10 on the charger at 4.20 V. The top 60 points of the projection are
  untested.
- **The gauge is a fit, not a fuel gauge.** `pct=` is the old linear indicator;
  `soc=` is the piecewise map above. Both are derived from V_REG, with no current
  measurement and no temperature compensation.
- **Idle below the floor is separate.** The 3550 mV guard stops playback; in
  standby the board runs on to the 3300 mV cutoff. The idle figure includes that
  leg; a user who never plays gets the full ~3 weeks.
- **Clock reconstruction.** One boot in the 12-10 file is flushed with a stamp
  2 h 49 m behind its true time (`TIME jumped=10158`); file order is not time
  order. All times here are rebuilt from `up=`, residual ≤ 3 s over 1,410 lines.
- **Session totals.** `battery_report.py` prints playback in two buckets and
  counts a *replaced* track (a `start` arriving while another plays) to the end
  of the run. With 0 `DROP` in the corpus the boundaries are complete, so this
  report closes a replaced session at the next `start`; that is why its 29 h 49 m
  differs from the tool's "16 h 45 m + 18 h 47 m" split. The measured 11 h 05 m
  run is unaffected.

## 5. What would settle it

1. **The §7 bench run**: charge to 4.2 V idle, unplug, rest 30 min, play one
   playlist untouched until the floor guard trips. That converts the 19 h
   projection into a measurement and is the only way to test the 4.00–4.20 V
   band.
2. **The same run on a 28-LED mask**, because the LED quiescent current is in
   both numbers and the product is not the bench unit.
3. **A real charge counter** (or the TP4056 `CHRG`/`STDBY` pins on a spare GPIO):
   idle time cannot be measured from a voltage that is flat by design.
4. Once a full-charge run exists, `soc=` needs no change — the map above is
   already logged on every `VOLT`.
