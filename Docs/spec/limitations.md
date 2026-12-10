# Known limits and rejected directions

> **Status:** current · verified 2026-12-10 · owner docs

What does not work yet, what is experimental, and the directions that were considered and
dropped. Behaviour that does work is documented under
[`Firmware/echoes_of_termina/docs/`](../../Firmware/echoes_of_termina/docs/); board detail is
under [`Hardware/PCBs/`](../../Hardware/PCBs/).

- **Bluetooth, SD playback and the console work without PSRAM.** The old limit — the
  portal could not coexist with the decoder — was removed by serving the pages from
  flash as build-time gzip and by vendoring the audio library with an 8×512 I2S DMA
  ring. Wi-Fi mode also hands the Bluetooth reservation back to the heap on the way in
  (~48 KB measured). PSRAM is still useful margin, and three IDF levers remain untried on
  the V2/V3 map:
  `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` (lwIP/net80211/pp/bt BSS into PSRAM),
  `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` (prefer PSRAM for Wi-Fi buffers) and
  `CONFIG_SPIRAM_SPEED_80M`. Even with PSRAM, IDF holds back 32 KB of DMA-capable
  internal RAM (`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL`), because DMA into external
  RAM has real limits.
- **The microphone is unbuilt.** The INMP441 is on the board and on its own I2S
  peripheral with its own pins, but there is no capture path in the firmware and
  nothing has been measured.
- **The C3 variant is retired.** No microSD slot, no audio stage, a show that had to fit
  in internal flash and a dialect that stopped at `SET` and `FADE`. The project was
  removed from the tree; see [Hardware](../../Hardware/README.md) for what the photos
  show.
- **Web radio is experimental, not PSRAM-only.** With the 8×512 DMA patch and the
  Bluetooth reservation released, a stream starts above 82 KB free (52 KB once the player
  exists) and the web-stream input ring is 24 KB usable — ~1.5 s at 128 kbit/s. One AAC
  stream played on the N4 bench; on the PSRAM-less boards that ring is still the only
  margin against Wi-Fi jitter, so expect stutter on a busy network. Echoes V2's PSRAM
  gives the library a 300 KB ring and the decoder and lwIP more room, and is the target
  once the PCB is respun. HTTPS needs ~60 KB after the player and is effectively
  PSRAM-only. The firmware refuses below the gates with the numbers instead of spending
  the heap and reporting "not a playable stream" six seconds later.
- **A long strip runs the generated animations slower by design.** The strip may hold
  8 % of the loop (`LIGHTSHOW_STRIP_DUTY_PCT`), so 28 LEDs run at the 60 fps ceiling and
  144 LEDs at ~18 fps; a longer strip or a heavier file gives up frame rate before the
  audio does.
- **The MAX98357A channel-select resistors decide which amplifier carries which
  channel.** Verify them per board before trusting a stereo test. The default value is
  1M for (L+R)/2; swap for 10k for the left channel and 220k for the right.
- **Marajoara V3 is routed and DRC-clean** (155 footprints, 758 tracks, 185 vias, 0
  unconnected). It adds a second LED channel and the PSRAM-safe pin remap, and its
  charger has no `CHRG#`/`STDBY#` taps to the MCU — charge state is inferred from the
  rail and cell ADC channels instead. The pin map, the deltas against `pinout.h`, and the
  pre-ship checklist are in
  [`Production review.md`](../../Hardware/PCBs/Marajoara_V3/Docs/Production%20review.md);
  the wall-UI rules are in
  [`gesture-map-v3.md`](../../Firmware/echoes_of_termina/docs/gesture-map-v3.md).
- **FTP is compiled out by default** (`PORTAL_ENABLE_FTP=0`): the object alone costs
  ~3 KB of static RAM and the portal covers file management. Add
  `-DPORTAL_ENABLE_FTP=1` to a local build to re-enable it.

## Rejected directions

- **The ESP32-S3 cannot carry this firmware as it stands, and the reason is the radio,
  not the RAM.** Espressif lists Bluetooth Classic (BR/EDR) as ESP32-only; the S3 is
  Bluetooth LE only, and A2DP — the profile the sink speaks — is a Classic one, so
  Bluetooth mode cannot be built on an S3 at all, and LE has no media-streaming profile
  this project could use instead. The S3's other famous gap, the internal I2S DAC, does
  not apply here: the MAX98357A is the DAC. Everything else in the BOM is present on the
  S3 — two I2S peripherals for the speaker and the INMP441, SDMMC, RMT for the LED data,
  up to 8 MB of octal PSRAM, an LX7 core with SIMD — but not more room where it counts:
  Espressif's own comparison puts a Wi-Fi station at 273 KB free on an S3 against 230 KB
  on an ESP32, and the ~32 KB of DMA-capable internal RAM the decoder waits behind is
  held back on both. It is still a new board rather than a substitution: GPIO22-25 do not
  exist on the S3 and carry the LED data line and I2C SCL today, the ADC is GPIO1-20
  only, `latch` on GPIO32 is not an RTC GPIO there and would not hold through a reset,
  and an octal-PSRAM module takes GPIO33-37 for flash and PSRAM — which is where the mic
  data line and the ADC input live now. It is a fallback, not a plan: board work stays on
  the ESP32 N8R2, and an S3 is judged against Marajoara V3's measurements rather than
  instead of them.
- **There is no on-board data path to the card, deliberately.** File management is the
  Wi-Fi portal or pulling the card and using a reader on the PC; USB-C on the board is a
  charging port and nothing else. A bridge MCU between the host and the ESP32 was the
  alternative and was rejected: it needs a second chip, a link and a protocol on both
  sides, and the card still ends up as the interface for anyone who will not use Wi-Fi —
  which makes the socket itself a product decision rather than a BOM line. The mask
  boards keep the hinged socket, which holds a seated card against a device that gets
  carried and hung; Echoes V2, which lives on a bench, takes a spring-loaded tray so the
  card can be swapped without fingernails.
- **A USB bridge was dropped on cost, not on speed.** The speed was never the binding
  constraint: a project is 2–5 MB — one song plus its lightshow — and uploads happen one
  project at a time. USB Full-Speed tops out at 12 Mbit/s (about 1 MB/s), and a plain
  USB-serial bridge at 2 Mbaud carries roughly 180 KB/s, which still moves a 5 MB project
  in well under a minute; a cheap CH340G-class chip would do the job. What ruled it out
  was the price of the convenience: a second chip, a link and a protocol on both sides,
  for file movement the Wi-Fi portal already covers — while bulk library management is
  what an SD card reader is for, at several hundred times the throughput. So the budget
  went elsewhere: one project at a time drops over the Wi-Fi portal, and the library is a
  card reader's job.
