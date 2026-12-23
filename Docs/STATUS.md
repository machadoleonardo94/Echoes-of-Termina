# Status — what is true today

> **Status:** current · verified 2026-12-10 · owner docs

Read this first; the detail lives in the documents each row points at. Everything here
was checked against the tree on the date above. "Proven on hardware" means a person
measured it, not that the code exists. The build and board rows, and the lines that
mention builds 65 and 66, were updated on 2026-12-22; the rest keeps the date above.

## Build

| | |
|---|---|
| Version | `0.9.1-pre`, build 67 in the tree |
| Targets | `echoes-v1` (N8, dual-slot), `echoes-v2` (PSRAM target, no board yet), `echoes-v1-n4` (4 MB, UART only, dev), `echoes-v1-n4-lite` (4 MB, console/card updates) |
| Released images | V1 N8 and N4, build 65, in [`releases/`](../Firmware/echoes_of_termina/releases/README.md) |
| Hardware testing | Build 65: no major problems reported, but it never ran on the 8 MB board used on 2026-12-22, which went from 64 to 66. Build 66: installed on that board over Wi-Fi from the SD card; boot, Wi-Fi, console pages, SD playback, and file create, upload, move and delete (also on the playing file) checked. Build 67: installed on the same board; the *always* radio setting checked, *playing* not. Web radio, light shows, Bluetooth, hotspot changes, the scheduled restart and the N4 targets are still to test |

## Boards

| Board | State | Next |
|---|---|---|
| Echoes V1 — `PCBs/Echoes_of_Termina` | Fabricated, the bench board. Pin map 4 / 13 / 25 / 27 / 26. | Regenerate its production package; it predates the pin revert. |
| Echoes V2 — `PCBs/Echoes_V2` | Work in progress: trimmed 2026-12-14 (no microphone, second amplifier or CH340; IMU added), layout unfinished; not fabricated; `production/` is empty. | On hold until V3 has proven PSRAM and its capabilities. |
| Marajoara V3 — `PCBs/Marajoara_V3` | Pending review before fabrication. Routed; production package 2026-12-14. The schematic has an HDC1080 (`U14`, `C47`, `C48`) that is not on the PCB. | Decide on the HDC1080, then close the order package. |
| Marajoara_PCB, Marajoara_V2 | Retired; kept for reference in `Hardware/PCBs/Archive/`. | — |

## Proven on hardware

- V1: Bluetooth A2DP and SD playback, gestures, the Wi-Fi console, standby and the latch,
  rail sag at 12 and 144 LEDs, and the battery gauge with `VOLT` telemetry (the
  2026-12-08…10 runs).
- N4: the console, and one AAC web-radio stream.

## Not proven

- PSRAM on any physical board.
- Every V3-only peripheral: microphone, second touch, second LED strip, cell ADC, `PWR_SRC`.
- The V3 mask chain, the DF13 harness, the latch on IO4, and the antenna inside the shell.
- OTA and the SD drop-in on hardware — both compile, neither has been through a power cut.
- Console authentication: there is none.
- The desktop editor against the AP-first console.

## Blocking the next milestone

- **V3 order package** — `U2` still carries the `ESP32-WROOM-32UE` footprint name, five BOM
  lines have no LCSC code, the board has no revision string, and the fiducial, silk and
  CPL items are open. The list is in
  [`Production review.md`](../Hardware/PCBs/Marajoara_V3/Docs/Production%20review.md) and
  Appendix B of the [evaluation](reports/2026/2026-11-28-repository-evaluation.md).
- **V3 firmware scope** — `button2`, `pwr_src`, `adc_cell` and `Strip_output` are pins, not
  features, and IRAM is within a few hundred bytes of full.
- **V3 power** — the fitted 2.5 A mux against a 4 A firmware budget.
- **Microphone** — no capture path, nothing measured.
- **Show content** — four authored shows parse as zero commands; the exporter is the suspect.

## Recently changed

- **2026-12-22** — build 67: a saved setting keeps the radio on while playing or always.
  On the V1 8 MB board the setting survives a restart, and *always* kept the radio on for
  seven minutes without an action. Below 3.55 V it gives way to the five-minute timer.
- **2026-12-22** — folders: `Executable/` is now `Software/`, `webpage2/` is `web/`, and
  the retired Marajoara boards are in `Hardware/PCBs/Archive/`.
- **2026-12-22** — build 66: the Power bench card ships in every image; the 20-day
  scheduled restart no longer waits for the network update service.
- **2026-12-15** — build 65: `webpage2/` is the only console page source, the SD browser
  opens at `/` with Move, firmware images carry a board marker, the N4 LITE target, and
  fixes from the [2026-12-14 audit](reports/2026/2026-12-14-firmware-and-v2-audit.md).
- **2026-12-14** — V2 trimmed; V3 `D10` changed to a 1N4148W and its production package
  regenerated.
- **2026-12-10** — documentation reorganised around the six roots; the README cut to a
  front door; V2 schematic and layout revised; console battery tile simplified.
- **2026-12-09** — ESPHome port of V1; update and release notes brought to build 64.
- **2026-12-08…10** — 55 h of battery telemetry and the V1 playtime benchmark.

## Where the detail is

| | |
|---|---|
| Divergences, open issues and the V3 production deltas | [Repository evaluation, 2026-11-28](reports/2026/2026-11-28-repository-evaluation.md) |
| What the V3 board promises | [`CAPABILITIES.md`](../Hardware/PCBs/Marajoara_V3/Docs/CAPABILITIES.md) |
| What the interface does | [`gesture-map-v3.md`](../Firmware/echoes_of_termina/docs/gesture-map-v3.md) |
| Every document, with its status | [Docs index](README.md) |
