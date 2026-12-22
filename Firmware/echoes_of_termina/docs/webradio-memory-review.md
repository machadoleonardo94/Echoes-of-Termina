# Reference review — how ESP32_WebRadio fits Wi-Fi + I2S without PSRAM

> **Status:** historical · verified 2026-12-02 · owner firmware

**Status:** review · `[MEM]` probes (build 12) · `send_P` + FTP-off + 28-LED default
(build 13) · vendored audioI2S, DMA 8×512 + flush clamp (build 14) · standby
telemetry fix + STA-first Wi-Fi (build 15) · recalibrated radio gates (build 16) ·
`audio_info` weak callback (build 17) · diagnostics cleanup + conditional Wi-Fi for
shows (build 18) · heap guards re-derived against the patched library (build 19) ·
2026-11-26
**Reference:** <https://github.com/michelep/ESP32_WebRadio>, local clone
`C:\Github\ESP32_WebRadio` at `25585b7` (2021-11-03), 625 lines, Arduino-ESP32
1.0.6, ESP32-audioI2S `783f67c`.

---

## 0. Short answer

The reference proves the coexistence is possible on a 4 MB, **no-PSRAM**
ESP32-WROOM: Wi-Fi STA + AsyncWebServer + ArduinoOTA + NTP + mDNS + SPIFFS +
the MP3 decoder + I2S + a Nokia LCD, from a single internal heap of roughly
200 KB (our own boot heap is 189 KB; its static footprint is ~15 KB smaller). It
is not a clever allocator; it is a *thin* firmware. Whatever is not the radio is
either absent, in flash, or freed.

It also pays the **same 54.8 KB Bluetooth reservation** we do: Arduino-ESP32
1.0.6 (`esp32_out.ld`) and 2.0.17 (`memory.ld`) both start `dram0_0_seg` at
`0x3FFB0000 + 0xdb5c`. So that hole is not why ours fails — but it is why the
reference's ceiling is ~200 KB and not ~255 KB.

The differences that matter are: a 32.2 KB page copied into a `String` on every
`GET /`, an LED RMT buffer committed at 144 LEDs on a 28-LED mask (13.8 KB), ~5.2
KB of FFT tables in RAM for an optional animation, a 3.1 KB FTP object that is
disabled, and the decoder being created **after** Wi-Fi instead of before it.
None of these is the radio.

---

## 1. What the reference actually contains

| Feature | In the reference | Memory-relevant detail |
|---|---|---|
| Wi-Fi | `WiFi.begin()` with credentials from SPIFFS | STA only, no captive portal, no WiFiManager |
| Web UI | `AsyncWebServer`, `serveStatic("/", SPIFFS)` | 10.5 KB `index.html` streamed from SPIFFS |
| JSON | `DynamicJsonDocument env(256)`; `config.json` 512 B | no per-request page build |
| OTA | ArduinoOTA, when enabled in config | same as ours |
| Time | NTP via `configTime` | — |
| mDNS | yes (`aiq-sensor`) | — |
| Audio | `Audio audio;` global | I2S installed in the constructor, **before** `setup()` |
| Decoder pump | `audioTask`, core 0, prio 15, 10,000 B stack | `audio.loop()` never runs in the web/display path |
| Files | SPIFFS only | no SD card |
| Controls | 3 buttons, polled | no gestures/UI overlay |
| Display | PCD8544, 84×48 | 504 B framebuffer, no framebuffer copies |
| LEDs | none (optional NeoPixel behind `#ifdef`) | — |
| FTP / telemetry / console | none | — |
| Streams | plain `http://` in the demo; https possible | TLS never exercised |

Static footprint of its `Audio` object (from the 2021 header): `m_outBuff`
2048×2×int16 = **8,192 B**, five 256-byte path/URL buffers = 1,280 B, filters
and state ≈ 0.5 KB → ~11 KB in `.bss`, plus 8 KB `InBuff` and 32 KB I2S DMA
(8 × 1024 frames) at run time, plus ~20 KB decoder on first frame.

The decoder is therefore close to ours in cost. Our `new Audio()` measures
46 KB, which is 32 KB DMA + 8 KB `InBuff` + the object + the newer library's
smaller output buffer. **The reference is not cheaper at audio; it is cheaper
everywhere else.**

---

## 2. What to copy from it

1. **Allocate the I2S DMA before the network.** A global `Audio` installs the
   driver during static construction, when the heap is one clean block; Wi-Fi
   then allocates around it. We do the opposite: `_ensure_player()` runs after
   Wi-Fi, mDNS, the portal, the LED RMT buffer and (usually) a page load have
   already fragmented the heap. Our own comment records the symptom: the install
   succeeds, but the system is left on a ~59 KB budget.
2. **Pump the decoder from its own task, not from `loop()`.** Their 10 KB stack
   is generous by our standards (4–6 KB would do), but the point is that a
   32 KB page write or a blocking `connecttohost()` cannot starve I2S. Ours
   does both inside `loop()`.
3. **Stream the UI from a filesystem; never build it per request.** 10.5 KB on
   SPIFFS, read in chunks, versus our 32.2 KB `PORTAL_HTML` copied into a
   `String` (see §5.1).
4. **Small state, small JSON.** A 256-byte `env` document instead of
   concatenating status JSON every 3 s.
5. **No captive portal and no second network service** in the radio build. A
   portal is a setup feature, not a playback feature.

Do **not** copy: the busy `while(1)` audio task with `disableCore0WDT()`, the
1.1 s tick that retries `playStream()` every ~11 s, or its `String`-per-display-
frame style. Those are 2020 Arduino idioms, not budget techniques.

---

## 3. Our measured budget (build 11, `echoes-v1-n4` ELF)

| Item | Bytes | Source |
|---|---:|---|
| DRAM total (`0x3FFB0000`–`0x40000000`) | 327,680 | linker map |
| Bluetooth controller hole (`0xdb5c`) | **56,156** | `memory.ld`, map |
| static `.data` + `.bss` | **77,840** | `nm` / map |
| heap at boot (`_heap_start`→`_heap_end`) | **193,680** (189 KB) | `nm` |
| IRAM used / free | 125,902 / 5,170 | map (`check_iram`) |

Build 12 adds only the probes in §7.1; it does not move these figures
(build 12 `echoes-v1`: 5,168 B of IRAM free, 79,524 B of static RAM; build 19
measures 5,128 B and 76,388 B).

Top static consumers:

| Consumer | Bytes |
|---|---:|
| FFT tables (`fft_re/im/win/tw/brev`, bins, levels) | 5,184 |
| `ftpSrv` (FTP is **off**, object still linked) | 3,144 |
| LED PCM ring + FFT level | 2,432 |
| BT statics (`adv`, `btc_a2dp_source`, `g_cnxMgr`, `transport`, …) | ~9,200 |
| cue buffers (`cue_sine`, chunk, up-sampled) | 2,048 |
| mDNS | 1,501 |
| lwIP dns/sockets/netdb/netif | ~2,600 |
| PHY (chip/cal/ana) | ~2,100 |
| `a2dp_sink` object | 764 |

Measured on the bench board (Echoes V1, 12 LEDs, FFT animation on, telemetry on).
Two runs: build 12 before the page/FTP fix, build 13 after it. The earlier
~105 KB figure was a different build/unit.

| State | build 12 | build 13 |
|---|---:|---:|
| `portal up` | 92 KB / 83 largest | **95 KB / 87 largest** |
| `GET /` before → after | 89 → 57 (**−32**) → 87, largest 83 → **47** | 92 → 86 (lwIP TX only), largest 83 → 75 |
| `radio: player up` (`new Audio`) | 41 (from 87) | 44 (from 90) |
| `radio: connected` | **30 / 24 largest** | **33 / 27 largest** |
| `radio: first frame` | 31, decoder **fails** | 34, decoder **still fails** |
| heap low-water during the attempt | 12 KB | **15 KB** |

So the page fix did what it was supposed to — the 32 KB copy and its 20 KB
largest-block collapse are gone — but it was not the last wall. The decoder is:
**22.7 KB in nine allocations, the largest 8.7 KB** (`MP3Decoder_AllocateBuffers()`,
sizes read from the linked function: 2,000 / 44 / 40 / 36 / 4,624 / 792 / 6,944 /
**8,708** / 28). At 33 KB free / 27 KB largest it manages ~14.5 KB, then cannot
place the 8.7 KB `SubbandInfo` block because the earlier blocks have chopped the
pool. Total free is not the constraint; the 8.7 KB contiguous hole is.

That is why the fix is the DMA size, not another few KB from the portal: halving
the I2S DMA (16×512 → 8×512, 32 KB → 16 KB) moves the connect moment from 33 KB
to ~49 KB, which leaves room for the 8.7 KB block.

---

## 4. Side by side

| Concern | Reference | Ours | Approx. delta |
|---|---|---|---|
| Web payload | 10.5 KB file in SPIFFS, streamed | 32.2 KB const, copied to `String` per `GET /` | **−32 KB transient** |
| Decoder allocation | before Wi-Fi | after Wi-Fi, on demand | fragmentation |
| Decoder pump | own task, core 0 | `loop()` | blocking |
| BT | not linked (hole still paid) | A2DP linked | **+9 KB static** |
| LEDs | none | RMT 13.8 KB at the code default 144 (2.7 KB at the product's 28) + ~5.2 KB FFT + 2.4 KB ring | **+10–21 KB** |
| SD | none | SD_MMC + file manager | +driver |
| FTP | none | 3.1 KB object, disabled | **+3.1 KB** |
| Telemetry | none | 1.2 KB queue when enabled | +1.2 KB |
| TLS | possible, unused | linked, gated at 60 KB free | 0 unless https |
| Page per request | small String | 32 KB String | −32 KB |

---

## 5. Why ours hits the wall

### 5.1 `GET /` allocates 32.2 KB

`_portal_root()` calls

```cpp
portal_server.send(200, "text/html", PORTAL_HTML);
```

`PORTAL_HTML` is a `const char[32,241]`, but `WebServer::send(int, const char*,
const char*)` is implemented as `const String passStr = (String)content;` before
delegating (`WebServer.cpp`). So every console load makes a **32 KB heap
String** — one allocation, at a moment when the free total is ~59 KB.
`send_P(200, "text/html", PORTAL_HTML)` uses `sendContent_P()` and costs zero
heap. The size is in the ELF: `_ZL11PORTAL_HTML` = 0x7df1 = 32,241 B, in
`.flash.rodata`.

This is the largest single avoidable allocation in the firmware, and it happens
exactly in the session where the user then presses Play.

### 5.2 The page write blocks the audio pump

Even without the copy, `sendContent_P()` issues one `write()` of 32 KB that
blocks until the socket drains. On 2.4 KB TCP segments and a slow client that is
hundreds of ms to seconds in `loop()`, while `player->loop()` is the thing that
refills I2S. The DMA holds 16 × 512 frames ≈ 186 ms. The reference avoids this
because its audio task is independent.

### 5.3 The decoder is built on a fragmented heap

`_ensure_player()` runs when a track/stream starts, i.e. after Wi-Fi, mDNS, the
portal, the SD driver, the LED RMT buffer and a page load. A 32 KB DMA install
and a later ~20 KB decoder block have to be found in the holes. Total free is
not the number that decides; `dma_largest` is.

### 5.4 https cannot fit, by design

`WiFiClientSecure` + mbedTLS handshake costs 30–40 KB. At 59 KB before the
decoder, the 60 KB gate is right — but it means no https on V1/V2/N4, and
that is a product decision, not a bug.

### 5.5 The LED and show path

RMT encoding bytes grow to the largest frame ever sent and never shrink: 96 B/LED
(13.8 KB at 144, 19.2 KB at 200, 2.7 KB at 28). Majora is a 28-LED mask; 144 is
the special-case strip. `MAJORA_LED_COUNT_DEFAULT` is nevertheless **144** in
`library_objects.h`, and the boot self-test (`main.cpp`) calls `show()` at that
count before anything can lower it — so a fresh Majora pays 13.8 KB for a frame
it never uses, and the RMT buffer keeps that size for the session even after the
count is set to 28. Changing the compile-time default to 28 removes 11.1 KB on
every unit; the 144/200 strip keeps its size through NVS/the UI.

A `.echoes` show adds 10.4 KB (200 × 52 B), but the radio stops shows, so that
one does not overlap a stream today.

**Long strips / heavy FFT — future direction, not now.** 28 LEDs is the product
baseline and the test target. Longer strips (56/84/112/140 = 1..5 pixels per band
per side) can be filled by computing the spectrum once against the 28-LED band
plan and replicating each band across its pixels, instead of growing the band
count with the strip. That keeps the per-frame analysis cost flat and lets the
`LED_FFT_MAX_BANDS` ceiling stay low. What still scales no matter how the bands
are mapped is Adafruit's RMT encoding buffer — 96 B/LED, i.e. 13.4 KB at 140 —
so if a long strip ever has to coexist with a stream, the RMT size is the number
to watch. Deferred until the 28-LED path is settled.

### 5.6 What `send_P()` fixes — and what it does not

`send_P(200, "text/html", PORTAL_HTML)` removes the 32.2 KB `String` on every
console load. On ESP32 the flash mapping makes this a true zero-copy path:

- `send_P(code, type, content)` computes `strlen_P(content)`, sets
  `Content-Length` from it, sends the header, then calls `sendContent_P()`.
- `sendContent_P()` → `_currentClientWrite_P()` → `WiFiClient::write_P()`, which
  in core 2.0.17 is literally `return write(buf, size);` — `PROGMEM` is ordinary
  memory-mapped `.rodata`, so there is no staging buffer and no copy.
- It still allocates a small `String header` (~150 B) and `char type[64]` on the
  stack. That is the whole cost.

Limits:

1. **It does not unblock the loop.** The 32 KB still goes out in one `write()`
   that loops on non-blocking `send()`/`select()` until the socket drains. On a
   LAN that is tens to hundreds of ms; if the client stops ACKing it is up to
   ~10 s (10 retries × 1 s select), and the partial count is ignored by
   `sendContent_P`, so the page is truncated. With 186 ms of I2S DMA, a reload
   *while a stream plays* can still underrun. Loading the page before pressing
   Play is unaffected. This fragility belongs to the monolithic-page approach,
   not to `send_P` — it exists today with the `String` path too.
2. **The page must stay a compile-time constant.** No templating/substitution
   (the reference's `setTemplateProcessor`) without building a `String` again.
   Our console is static HTML + JSON polling, so this costs nothing today.
3. **Length is `strlen_P`.** NUL-terminated only; if the page is ever chunked,
   see the note in §5.7.
4. **It also removes a silent failure mode.** Today, if the 32 KB `String`
   allocation fails, `passStr.length()` is 0, `send()` logs "content length is
   zero" and the browser gets a blank 200. At ~59 KB free that is a realistic
   outcome; with `send_P` it cannot happen.

So: adopt `send_P` for memory, and treat "page load during playback" as a
separate scheduling fix (decoder task), not as part of this change.

### 5.7 Decisions recorded (2026-11-26 review)

- **`send_P()` implemented in build 13.** The 32.2 KB `String` is gone. A short
  I2S hiccup while the page is served is accepted: the console is loaded once per
  session, not refreshed, so the decoder-task rework is not a prerequisite.
- **Static page accepted for now.** No server-side templating. If that is ever
  needed it goes back through a `String` (or a streamed builder), and that is a
  new budget decision, not a `send_P` regression.
- **Note — if the page is ever split into chunks:** every piece must be
  NUL-terminated and its length passed explicitly (`send_P(..., len)` /
  `sendContent_P(piece, len)`). `send_P` without a length runs `strlen_P` over the
  whole array; handed a non-terminated chunk in the middle of the page it would
  walk into whatever follows in `.rodata` and set a wrong `Content-Length` (or
  stream unrelated flash). The current page is one NUL-terminated literal, so it
  is safe as-is; this constraint only appears the day we chunk it.

### 5.8 The teardown crash is a library defect

The second attempt in the build-12 log panicked right after an https refusal
(`Guru Meditation Error: Core 1 panic'ed (LoadStoreError)`, `EXCVADDR:
0x40000000`). The printed ELF sha256 `69c013ce…` matches the local
`echoes-v1-n4/firmware.elf`, so the backtrace resolves exactly:

```
delete player            wifi_portal.h:3852
Audio::~Audio()          Audio.cpp:304
Audio::setDefaults()     Audio.cpp:326
Audio::playI2Sremains()  Audio.cpp:2300
Audio::playChunk()       Audio.cpp:2394   <- fault
```

`playI2Sremains()` sets

```cpp
m_validSamples = m_i2s_config.dma_buf_len * m_i2s_config.dma_buf_count; // 512*16 = 8192
```

but `m_outBuff` is `int16_t m_outBuff[2048*2]` = 4,096 entries and `playChunk()`
indexes it as `m_outBuff[m_curSample*2]`. The flush therefore reads up to index
16,383 — **24 KB past an 8 KB array**. It is a load, so it corrupts nothing, but
it feeds heap garbage to I2S and, when the `Audio` object happens to sit near the
top of DRAM, the last read lands on `0x40000000` (top of DRAM) and panics. That is
why teardown usually survives and sometimes does not: it depends on where
`new Audio()` landed.

Present in registry 2.3.0 (latest in the ESPHome fork) and in the 2021 line the
reference used. Upstream `master` is a different 4.x library that requires IDF 5
and PSRAM — not a drop-in for core 2.0.17.

**Fix (two lines in `Audio.cpp`), applied in build 14:**

```cpp
m_validSamples = m_i2s_config.dma_buf_len * m_i2s_config.dma_buf_count;
const int16_t flushMax = (getChannels() == 2) ? 2048 : 4096;
if (m_validSamples > flushMax) m_validSamples = flushMax;
```

and, in the constructor, `dma_buf_count = 8` (8 × 512 = 16 KB instead of 32 KB) —
the same patch that gives the stream the 16 KB it is missing. The library is now
**vendored** at `lib/ESP32-audioI2S/` (2.3.0, ~0.96 MB of source; the registry
package is removed from `lib_deps` so LDF cannot pick two copies). Patches are
marked `PATCH (Echoes)` in `lib/ESP32-audioI2S/src/Audio.{h,cpp}`: the two above,
plus (build 53) a dropped-frame counter in `playSample()` that the `[AUDIO]` probe
reports as `drop=`, with its `log_e` rate-limited to one line per 1000 frames so a
stalled port cannot bury the log at 48 kHz.

### 5.9 AAC streams crashed on a null weak callback (build 16 → 17)

Build 16 finally got a stream to the decoder — portal 95, player 61, connected
51, first frame 52 KB — and then:

```
Guru Meditation Error: Core 1 panic'ed (InstrFetchProhibited)
PC 0x00000000  EXCVADDR 0x00000000
Audio::sendBytes → Audio::showCodecParams → audio_info   (call to address 0)
```

The stream (`antena1.newradio.it/stream`) is **AAC**, and
`Audio::showCodecParams()` calls `audio_info()` **without a null check** in its
AAC branch (`Audio.cpp:4003/4008/4012`); the WAV error path at `:1275` does the
same. The library declares `audio_info` weak and its examples define it; this
firmware defined `audio_showstation`, `audio_showstreamtitle` and
`audio_eof_stream`, but not `audio_info`, so an AAC stream jumped to 0. MP3
files and streams never reach that branch, which is why the SD path was fine.

Fix (build 17): `audio_info()` is now defined in `wifi_portal.h` (it logs the
library's messages, so the codec parameters appear in the serial log), and the
three unguarded call sites are wrapped in `if(audio_info)` in the vendored
library. `nm` confirms the reference resolves: `W _Z10audio_infoPKc` at
`0x400dc728`.

Worth noting for the memory question: the crash happened **after** the first
decoded frame, so the AAC decoder had already allocated its buffers and decoded
at 51 KB free. The memory wall is behind us; what remains is decoder coverage.

**Result (build 17):** the stream plays. `antena1.newradio.it/stream` is AAC
**ADTS**, MPEG-4 Low Complexity, 48 kHz stereo at ~84 kbit/s. Live heap along the
path:

| Point | free |
|---|---:|
| portal up | 95 KB |
| `new Audio()` (8×512 DMA) | 62 KB |
| `connecttohost()` (InBuff + TCP) | 51 KB |
| `AACDecoder_AllocateBuffers()` | 27.5 KB |
| streaming | **23–30 KB** |

and the teardown is clean (`Audio path released: 27 → 88 KB`) — the flush clamp
holds.

`_ensure_player()` also calls `setBufsize(1600 * 4, -1)`, so the input buffer is
**4,800 B usable** (the library logs `inputBufferSize: 4799`), not the 8,000 B
default. At 84 kbit/s that is ~0.46 s of stream buffer on top of 93 ms of DMA;
fine on a LAN, and the first thing to raise if dropouts appear. **2026-11-29:
raised to `1600 * 12` (19,200 B allocated, 17,600 B usable, ~1.1 s at 128
kbit/s) after the BT release, then to `1600 * 16` for web streams (25,600 B
allocated, 24,000 B usable, ~1.5 s at 128 kbit/s) once that room was measured;
the 4.8 KB figure is the build-17 measurement.** SD playback keeps `1600 * 4`:
a card read needs no network jitter margin and the show path needs the heap more.

### 5.10 Standalone playback no longer needs the Wi-Fi teardown (build 18)

The SD path used to call `wifi_disable_for_show()` unconditionally. With the
8×512 DMA that became a budget decision:

| Item | Cost |
|---|---:|
| player (8×512 DMA + object) | ~30 KB |
| InBuff 4.8 + MP3 decoder 22.7 + file/SD ~5 | ~32 KB |
| `.echoes` buffer, now sized by count | 12 LEDs 624 B · 28 LEDs 1.5 KB · 200 LEDs 10.4 KB |
| RMT frame | 28 LEDs 2.7 KB · 144 13.8 KB · 200 19.2 KB |

From ~93 KB free with the portal up, a 28-LED show lands at ~28 KB free; a
200-LED strip does not fit alongside Wi-Fi. `_play_standalone()` therefore keeps
the network when free ≥ **85 KB** with a show (≥ **70 KB** audio-only) and the
strip is ≤ **56 LEDs**, and drops it exactly as before otherwise — the fallback
still matters for long strips and tight heaps.

Two supporting changes: `lightshow_play()` now allocates `majora_led_count`
pixels instead of `MAJORA_MAX_LEDS` (10.4 KB at every length), and the portal
stops a running show before changing the count, because that buffer is no longer
sized for the maximum.

---

## 6. Levers, in payoff order

### A. No feature loss

| Lever | Saves | Risk / cost | Effort |
|---|---:|---|---|
| `send_P()` for the console page | **32.2 KB transient** | none for memory; page load may hiccup I2S, accepted (§5.7) | done (build 13) |
| Compile `ftpSrv` out when `PORTAL_ENABLE_FTP=0` | 3,144 B static → heap | none (feature already off) | done (build 13) |
| FFT tables → `const` in flash, or lazy, or compiled out | ~5.2 KB static | FFT is an optional animation, not core; tables are constant after init | small |
| `MAJORA_LED_COUNT_DEFAULT` 144 → 28 (Majora is the product) | **11.1 KB** (13.8→2.7) | the 144/200 strip keeps its size via NVS/UI | done (build 13) |
| Stop OTA/mDNS while a stream is active | ~2–4 KB | OTA unavailable during playback | small |

### B. Feature cuts (product decisions)

| Lever | Saves | Trade |
|---|---:|---|
| HTTP-only on non-PSRAM (keep the gate) | 30–40 KB when https is tried | no https streams on those boards |
| Drop FTP entirely | 3.1 KB + flash | none today (default off) |
| Telemetry off during radio | 1.2 KB | no event log while streaming |
| `.echoes` shows never start while radio active | 10.4 KB | already the behaviour |
| `setBufsize()` 8 KB → 4.8 KB (`1600*4`) in `_ensure_player` | 3.2 KB | done historically; **web streams now use 24.0 KB usable (`1600*16`) on 2026-11-29** after the BT release (17.6 KB first, then 24.0 KB), costing 19.2 KB; SD keeps 4.8 KB |

### C. Structural

| Lever | Saves | Trade |
|---|---:|---|
| I2S DMA 16×512 → 8×512 (library patch/fork) | **16 KB** | 93 ms instead of 186 ms of buffer; underrun risk |
| Player/task restructure (decoder task, 4–6 KB stack) | none directly; protects the 32 KB DMA from page-load stalls | 4–6 KB stack |
| WiFi mode releases the BT reservation (`esp_bt_mem_release`) | **~55 KB hole + ~13 KB statics** | none today: switching to Bluetooth already restarts, and the release is per-boot (done 2026-11-29) |
| PSRAM board (V2) | already 300 KB `InBuff` | none; keep the path |

The BT row is the one that changes the class of device: it is exactly the
50 KB the reference never has to think about because it has no Bluetooth at all.
It is no longer a separate build: `setup_wifi_mode()` calls
`esp_bt_mem_release(ESP_BT_MODE_BTDM)` before `net_begin()`, and
`bt_memory_released` keeps the one Wi-Fi-mode A2DP read (`is_connected()` in
`power_saving.h`) away from the released stack. The V1 log measured 178 → 226 KB
(+48 KB, largest block unchanged at 107 KB), and the decoder then ran at 91 KB
free with no SD card. The mode switch already ends in `ESP.restart()`, so the
"cannot use Bluetooth until reboot" restriction costs nothing.

The page payload is now generated, not shipped verbatim: `tools/build_web.py`
reads the canonical `webpage2/*.html`, strips the preview block, full-line JS
comments and indentation, and gzips both pages into `src/generated/web_pages.h`.
The firmware serves the gzip bytes with an explicit
length and content-hash ETag (`Cache-Control: no-cache`, `304` on revalidation).
There are no page literals left in `wifi_portal.h`;
`echoes-v1` flash dropped by ~67 KB while the transfer size fell from ~90 KB per
page to about 9.7 KB (`/`) and 14.1 KB (`/control`). This is a flash and
loop-time win, not a heap win — the old `send_P` path was already zero-copy.

---

## 7. Suggested order (when we touch code)

1. **Measure first, no code:** record `[MEM] free/int/dma/dma_largest` at
   portal-up, `new Audio()`, stream connect, first decoded frame, and while
   loading `/`. The existing `_log_mem()` already prints these.
2. `send_P()` — removes the largest spike for one line; the page-load I2S
   hiccup is accepted (§5.7), so no scheduling rework is needed with it.
3. Compile out `ftpSrv`; make the FFT tables const or lazy; set
   `MAJORA_LED_COUNT_DEFAULT` to 28.
4. Defer the decoder-task rework — it becomes worthwhile only if page loads
   during playback stop being rare.
5. Only then consider the DMA split (16×512 → 8×512) against a real stream.
6. The BT-free *boot* is now the default in Wi-Fi mode (2026-11-29); the
   Bluetooth mode keeps the reservation because it initialises the controller.
7. Measure the actual `esp_bt_mem_release()` delta on V1: the linker hole is
   56,156 B and the BT statics are ~13 KB, but the heap gain and largest block
   must be read from the `[MEM] BT release` line, not assumed.

### 7.1 Build 12 — the `[MEM]` probe set

Added to confirm §3 on hardware before changing any budget. No behaviour change:
the probes only log. `echoes-v1` and `echoes-v1-n4` both compile
(`echoes-v1`: IRAM 5,168 B free, unchanged).

The line is now:

```
[MEM] <tag> free=<K> int=<K> dma=<K> dma_largest=<K> min=<K> psram=<K>
```

`min` is the lowest free heap since boot, which is how the page's transient 32 KB
stays visible after it is freed. `psram` is 0 on V1/N4.

| Tag | Where | What it isolates |
|---|---|---|
| `boot: ready` | end of `setup()` | baseline before any request |
| `portal up` | end of `start_wifi_portal()` | Wi-Fi + mDNS + server + routes |
| `ota up` | after `setup_OTA()` | OTA's socket/task |
| `GET /: before` / `page built` / `after` | `_portal_root()` | the 32.2 KB `String` peak |
| `radio: before player`, `radio: player up` | `_radio_open()` | the ~46 KB player |
| `radio: connected` | after `connecttohost()` | TCP/TLS + HTTP header cost |
| `radio: first frame` | `_radio_poll()` | decoder buffers — the real "playing" cost |

The `GET /` probe builds the `String` explicitly so the peak can be logged before
the send; it is the same allocation `send()` makes internally
(`WebServer.cpp:441`) and it disappears with the `send_P()` change.

Capture protocol — one boot, one stream:

1. Flash build 12, serial at 115200; keep the whole boot log.
2. Load `http://echoes.local/` once (record the three `GET /` lines).
3. Start `http://stream.laut.fm/lofi` (console button or `POST /api/radio/play`).
   Record `radio: before player` → `new Audio: before` → `new Audio: after` →
   `radio: player up` → `radio: connected` → `radio: first frame`, plus the
   `[RADIO] decoder running: rate=… ch=… bits=…` line.
4. Reload the page **while the stream plays** — this is the peak that decides
   whether the 32 KB copy is the wall.
5. Stop the stream, then paste the block verbatim.

Shapes to compare against (predicted, not measured): `portal up` ≈ 105 KB,
`page built` ≈ portal − 32 KB, `player up` ≈ portal − 46 KB, `first frame` ≈
`player up` − decoder buffers.

**Build 13** replaces the page probe with `send_P()` (the two `GET /` `[MEM]`
lines stay, so the absence of the 32 KB drop is visible), compiles `ftpSrv` out
(+3,144 B of heap; V1 static RAM 79,524 → 76,380 B, IRAM 5,168 → 5,128 B), and
sets `MAJORA_LED_COUNT_DEFAULT` to 28. Predicted after it: portal ~95 KB, no
page-load drop, player ~49 KB, connect ~38 KB — enough for the ~21 KB decoder,
with less margin than the DMA patch would give.

**Build 14** vendors `ESP32-audioI2S` at `lib/ESP32-audioI2S` with the DMA 8×512
and flush-clamp patches (§5.8). **Build 16** recalibrates the radio preflight gates
that had been added to `wifi_portal.h` after this review and encoded the pre-patch
budget (32 KB DMA, "decoder needs ~75 KB"), so a 91 KB board was refused with "a
stream needs ~120 KB". With the 8×512 patch the measured path is 30 (player) + 11
(connect) + 22.7 (decoder) ≈ 64 KB; the gates are now **75 KB** before the player
and **45 KB** after it, both with margin. The same log confirmed `send_P` under
load: `GET /` 92 → 90 KB with `dma_largest` unchanged at 83 KB.

**Build 15** adds two things found in the field
logs: the standby telemetry fix (a 10 s light-sleep cycle was logged as a `WDT`
stall — 2,823 false records, 150 KB, in one 8 h standby; now only the aggregated
`WAKE` is written) and STA-first Wi-Fi setup (the AP radio was being started at
boot, adding beacons to the same instant as the calibration spike). The N4 env
also caps TX at 11 dBm until association completes as a bench workaround for the
V1 rail; it cannot help the `esp_wifi_start` calibration spike itself.

**Build 18** removes the `[MEM]` probe set (the `_log_mem()` function and its 16
call sites), throttles `[ENV]` to 10 s, zeroes the PCM ring on release so a
stopped stream stops reporting a stale level, and gates the library's
`audio_info()` trace behind `-DECHOES_AUDIO_TRACE=1`. It also makes the SD Wi-Fi
teardown conditional (§5.10).

---

## 8. Documentation drift (fixed 2026-11-26)

`docs/web-radio.md` was written at build 10 and said the feature was viable
**only** with PSRAM, quoting ~91 KB idle / ~45 KB with a player. The note now
carries the build-19 figures: portal ~95 KB, `new Audio()` ~62 KB, connected
~51 KB, and the 75/45 KB gates. The reference also contradicted "PSRAM is
decisive": it streams happily with the same kind of small internal input buffer
we use (4.8 KB as configured). The honest statement is:

> PSRAM makes the stream robust to jitter; internal RAM is enough for the radio
> if the peak allocations around it are controlled.

`docs/wifi-console-evaluation.md` §2.4 still has the older 45/86/51 KB table. It
is an evaluation snapshot, not a current measurement; point at this note rather
than repeat the numbers.

---

## 9. Sources

- Reference: <https://github.com/michelep/ESP32_WebRadio> (local clone,
  `25585b7`); `ESP32_WebRadio.ino`, `config.ino`, `webserver.ino`, `data/`.
- Reference library at its pinned commit:
  <https://raw.githubusercontent.com/schreibfaul1/ESP32-audioI2S/783f67c/src/Audio.h>
  and `Audio.cpp` (8 × 1024 DMA, `m_buffSizeRAM = 1600*5`, `m_outBuff[2048*2]`).
- Arduino-ESP32 1.0.6 linker layout: `tools/sdk/ld/esp32_out.ld` (`0xdb5c`).
- Our numbers: `build/echoes-v1-n4/firmware.map`, `firmware.elf`
  (`nm -S`), `tools/sdk/esp32/ld/memory.ld`, `src/services/wifi_portal.h`
  (`_log_mem`, `_ensure_player`, `_play_standalone`, `start_wifi_portal`),
  `src/services/led_config.h`, `src/services/led_animations.h`,
  `src/services/lightshow.h`, `libraries/WebServer/src/WebServer.cpp`.
