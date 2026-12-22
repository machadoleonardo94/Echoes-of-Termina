# Webpage 2

> **Status:** current · verified 2026-12-15 · owner firmware

The console pages. `webpage2/portal.html` and `webpage2/control.html` are the
canonical source for every firmware variant; `tools/build_web.py` generates the
compressed assets served at `/` and `/control`. The pages served before are
archived in `src/services/webpage_old.h`.

## What is in the tree

| Path | Role |
|---|---|
| `src/services/wifi_portal.h` | the console server and the include of the generated pages |
| `src/services/webpage_old.h` | the legacy pages, not compiled, kept for comparison |
| `src/services/battery_gauge.h` | held state of charge for the Battery metric |
| `src/generated/web_pages.h` | regenerated gzip arrays and ETags |
| `webpage2/portal.html` | canonical source of the main window, with a preview mock |
| `webpage2/control.html` | canonical source of the control panel, with a preview mock |

The build strips the preview block and the full-line JavaScript comments, then gzips
the pages into `src/generated/web_pages.h`. There is no merge step and no second copy
of the page in the firmware source.

The SD card card starts at `/` and manages the whole card, including the firmware
files at the root. **Move** uses the existing `/api/rename` endpoint with a
destination folder; playback still accepts only `/Echoes/...`. The Updates card
shows **Force recovery** on every board that can stage an image.

## Flashing

```sh
python tools/build_web.py          # already run; the PlatformIO pre-hook runs it too
pio run -e echoes-v1 -t upload     # 8 MB V1, OTA
pio run -e echoes-v1-n4 -t upload --upload-port COM<n>   # 4 MB bench unit, UART
```

The page ETags are content hashes, so a browser that cached the old page fetches the
new one on the next load without a hard refresh. The built images are
`.pio/build/echoes-v1/firmware.bin` and `.pio/build/echoes-v1-n4/firmware.bin`.

## Battery gauge

Device Status reads **Battery**: `85%, 3980 mV`. The charge-direction state is
telemetry-only: V1 has no VBUS sense and the trend FSM was not reliable enough
for the console, so the tile shows only the held percentage and the cell mV.
The millivolts are the cell: V1 reads V_REG, which is the cell node; V2/V3 pass
the separate cell divider. The 5 V rail is never used.

The gauge is trend based (owner's rule, 2026-12-08):

- Curve: 3300 mV = 0, 3600 mV = 5%, 4000 mV = 90%, 4150 mV = 100%.
- The last 10 minutes of cell samples are kept, and the window range sets the state:
  - current at the window high with at least a 10 mV range: `charging`, and the
    percentage may rise with the curve;
  - current at the window low: `discharging`, and the percentage keeps the lowest
    value it has shown;
  - in between: the state and the percentage hold. A flat window clears the state;
    the next high or low starts a new one. The hold is a dead band, not a cap.
- A flat rail at 4.0 V or more for 30 minutes is `full`; 4.15 V or more for 30
  minutes is `full` whatever the slope. That is the practical anchor in §3.4 until
  the charge run measures end of charge.
- On the charge side the curve is applied to the terminal voltage, so the percentage
  reads high while charging (3980 mV shows 85%). A flatter charge curve is the
  alternative once the end-of-charge run anchors it.

The state is still computed and logged (`st=` in telemetry, `batt_state` in
`/api/status`); the portal ignores it and shows only percentage and mV.

Telemetry: every VOLT record now carries `soc=` (the gauge curve's instant value on the
cell) next to the unchanged `pct=`, plus `st=` and `win=` (the state and the 10 minute
window range), and the track-boundary sample is tagged `at=eof`. The serial log gets one
`[BATT] old -> new` line per state change with the window min/max. `/api/status` adds
`batt_mv` (the cell), `batt_pct` (-1 until the first sample) and `batt_state`; the
console reads only the first two.

## Going back

`webpage_old.h` is an archive of the pre-redesign pages, not a build input. Restore an
old page from git history rather than copying the archive back into the build.

## Opening the drafts

Double-click `webpage2/portal.html` or `control.html`. `mock.js` answers the `/api/*`
calls with sample data, so the cards render as they do on the board. The firmware
payload does not contain the mock; the preview block is stripped by `tools/build_web.py`.

## Dropdowns

Six new `<details>` blocks, styled like the radio section:

| Page | Summary | Holds |
|---|---|---|
| Main | Brightness, current and layout | max-current math and the remap order |
| Main | Alarm and Wi-Fi | RAM, Wi-Fi dropping while it rings |
| Control | SD card throughput | the benchmark method and its preconditions |
| Control | How the update is checked | what is verified before the inactive slot is written |
| Control | About power off | battery decouple, alarm behaviour, Q1/Q3 note |
| Control | Pack format | PCM format and the converter command |

The Power card reads: reboot restarts, sleep is the PROG-hold state and keeps an armed
alarm. Power off moved into the dropdown as **decouples the battery, needs a cold boot
to return**, with the latch timing and the Q1/U2/Q3 line below it. The power-off confirm
dialog lost the hardware paragraph; it now says the battery is decoupled and an armed
alarm will not ring.

## Main page jargon

Everything the old main page called by its engineering name:

| Before | Now |
|---|---|
| FFT spread | Frequency spectrum |
| Audio envelope | Level bar |
| Strip (no remap) | Strip (no mask) |
| Mask A / B (eyes mid, eyes bass) | Mask A / B (eyes on mid frequencies / bass) |
| Stream URL | Stream link |
| Play URL | Play stream |
| Requesting NTP / NTP requested | Asking the time server / Asked the time server |
| NTP synced / NTP stale | internet time synced / internet time stale |
| Input ring: 24.0 / 24.0 KB buffered (full) | Buffer: 24.0 of 24.0 KB (full) |
| 180 KB heap | 180 KB free RAM |
| no PSRAM | removed from the main page (still shown on the control panel) |
| Manual date and time (device local time) | Manual date and time (board clock) |
| Ren / Down | Rename / Save |
| card track | SD track |
| Max current (... LEDs at white) | Max current (... at full white) |

The control panel keeps its technical vocabulary on purpose: it is labelled maintenance
and diagnostics, and UART, OTA, SHA-256, TLS, PSRAM and V_REG are the words the people
using it need.

## Other copy changes

- Status lines use a period instead of a dash: "Playing. Wi-Fi may be off...",
  "Offline. The board may be playing...", "Time not set. Use Sync now or Set time."
- "The LED strip has its own separate brightness slider" is now one line in the Volume
  card; the LED card no longer repeats it.
- The LED card dropped "Pressing Play normally keeps Wi-Fi up; only a tight heap drops
  it". The Play flow already says it when it matters.
- "1 file(s)" is now singular or plural in the log summary; the upload messages say
  "N left".
- The power-off, reboot, sleep and Bluetooth confirms name this page instead of "the
  console", and drop the internal asides.

## Verified

- All element ids are unchanged (the scripts bind by id).
- `<div>` and `<details>` counts balance on both pages.
- The inline scripts pass `node --check`.
- Visible note copy: 199 -> 98 words on the main page, 570 -> 355 on the control
  panel. Another 134 and 229 words sit behind the summaries.
- Gzip: 11195 -> 10958 B for the portal, 14667 -> 14755 B for the control panel.
- Both targets compile with the gauge: `echoes-v1` at 53.8% flash (2,221,485 B),
  `echoes-v1-n4` at 53.4% (2,204,225 B). RAM 83,724 / 83,740 B. The IRAM check still
  passes at 126,024 of 131,072 B used, 5,048 B free.
- Gauge curve spot checks: 3300 -> 0, 3600 -> 5, 3800 -> 47, 4000 -> 90, 4150 -> 100.
- Trend simulation: +110 mV/h reads `charging` within 6 to 10 minutes and the value
  rises; -70 mV/h reads `discharging` and falls; a +50 mV step reads charging for one
  window, then the state clears and the value holds.

## Still open

- The download button says **Save** to keep the row narrow on a phone. **Download** is
  clearer if you accept the wider row.
- "Source" is still the word for whatever is playing ("Play the last source"). It is
  consistent with the deck tooltip; say if you want "input" or "playback" instead.
