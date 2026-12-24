# Firmware review notes — boards and power guardrails

> **Status:** draft · verified 2026-12-24 · owner firmware

Research notes for a later firmware review, written while the Echoes Lite
(`ECHOES_V2`) board was being laid out. Nothing here has been implemented or tested
on hardware. The aim of the review: one set of guardrails that is right for V1,
Lite and V3, instead of V1 limits applied to all three.

## 1. What changed on the Lite board

| Item | Before | Now | Firmware effect |
|---|---|---|---|
| Voltage dividers (IO36 rail, IO39 cell) | 440k over 100k, ×5.4 | 220k over 100k, **×3.2** | `ADC_RAIL_SCALE` and `ADC_CELL_SCALE` are shared by V2 and V3 in `pinout.h`; V2 needs its own value. V3 stays at 5.4. |
| ADC range | 12 dB for every board | 6 dB suits the Lite (up to 1.75 V at the pin, 5.6 V input) | Attenuation and calibration must be set per board, together. |
| Charger | TP4054, about 0.45 A | TP4056, about 0.8 A | None directly; see the USB budget below. |
| Charging status | LED only | **IO5**, low while charging | New input. Needs `INPUT_PULLUP`: there is no external pull-up. |
| Download mode | Diode pulled IO2 low with BOOT | Hidden **FLASH** button links IO0 and IO2 | None. BOOT (IO0) no longer disturbs the SD card, so it is safe to read during playback. |

IO5 is a strapping pin. Low at boot only changes SDIO slave timing, which we do not use.

## 2. Reading the power state

`PWR_SRC` (IO35) and the charging signal are not read by the firmware today.

| `PWR_SRC` | Charging (IO5) | Meaning |
|---|---|---|
| Low | High | Running on battery, **or an LM66200 fault** |
| High | Low | On USB, charging |
| High | High | On USB, not charging: full, or no battery fitted |

- `PWR_SRC` follows the higher of the two inputs. It is not a "USB is good" signal.
- With USB connected, the rail reading is the USB voltage. Only the cell reading (IO39)
  describes the battery, and it reads high while charging.

## 3. Guardrails to review

1. **Which voltage each guard uses.** `POWER_OFF_CUTOFF_MV` (3300) and
   `POWER_AWAKE_FLOOR_MV` (3550) come from V1 rail measurements. Decide rail or cell for
   each guard on Lite and V3. The Lite adds the LM66200 (about 40 mΩ) to the path.
2. **LED budget per board.** The owner can set up to 2000 mA. On the Lite, the LM66200
   carries LEDs, amplifier and ESP32, and is limited to 2.5 A. Proposal: 1500 mA maximum,
   1000 mA default. `POWER_DRAIN_MAX_MA` (4000) does not apply there. Related: H7 and H9 in
   the 2026-11-28 evaluation.
3. **Weak USB supplies.** Charging takes about 0.8 A before any load. If the USB voltage
   drops below the cell, the LM66200 moves to the battery in microseconds. Consider dimming
   the LEDs when `PWR_SRC` flickers or the rail sags on USB.
4. **Latch on USB.** The battery can take over only while the latch is on. Confirm that it is
   set early in boot and held through resets and sleep.
5. **Weak or recycled cells.** Units use drone, vape and salvaged cells. The stress test
   measures internal resistance on V1; check that it uses the right scale and voltage on
   the Lite, and that its suggested budget respects the board maximum.
6. **ADC accuracy.** Average several samples, and consider a one-point calibration per
   board stored in NVS.

7. **Factory reset.** Nothing in the firmware clears the saved settings; today that means
   erasing the flash over serial. Decide whether a button gesture should do it.

## 4. Questions for the bench

- How does the cell reading compare with a meter at 3.3, 3.7 and 4.2 V, with Wi-Fi off and on?
- Does the rail hold when USB is pulled out at full LED budget with audio playing?
- How hot does the TP4056 get at 0.8 A with a nearly empty cell? It reduces current by itself
  when hot.
- Does a 1 A USB supply survive charging plus LEDs plus audio?

## 5. Sources

- Board: `Hardware/PCBs/Echoes_V2`
- Code: `pinout.h`, `readings.h`, `power_saving.h`, `power_guard.h`, `led_config.h`,
  `components/SDCARD/setup.h`
- [Repository evaluation, 2026-11-28](2026-11-28-repository-evaluation.md): issues H4, H5, H7, H9
- [LM66200 datasheet](https://www.ti.com/lit/gpn/lm66200)
