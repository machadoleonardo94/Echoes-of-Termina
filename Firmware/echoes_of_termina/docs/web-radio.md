# Web radio — feasibility and implementation

> **Status:** current · verified 2026-11-26 · owner firmware

**Status:** implemented, experimental · 2026-11-26 · build 19  
**Question:** can Echoes play an internet radio stream, and can the console hold a
custom URL plus three favorites?  
**Short answer:** yes. The build-10 version of this note concluded “PSRAM only”;
that is superseded. The vendored audio library (8×512 DMA) and the 82/52 KB
preflight gates let a plain-HTTP stream start on the PSRAM-less boards too, and
one AAC stream played on the N4 bench. PSRAM still decides how much jitter margin
there is — the internal ring was 4.8 KB until 2026-11-29, then 17.6 KB, and is now
24.0 KB usable on PSRAM-less boards — and HTTPS remains effectively PSRAM-only.
The two URLs supplied for testing are web pages, not streams; neither can play.

---

## 0. Decision summary

| Question | Answer |
|---|---|
| Can the console take a custom URL? | Yes: `POST /api/radio/play` with `url=` |
| Play/pause from the console? | Yes: `/api/radio/pause` toggles; Wi-Fi stays up |
| Store favorites? | Yes: three slots in NVS (`radio/fav0..2`), editable from the page |
| Which boards? | **Echoes V2** (PSRAM, 300 KB ring) is the robust target. V1/N4 start a plain-HTTP stream above 82 KB free; their internal ring is now 24.0 KB (4.8 → 17.6 → 24.0 KB), so they tolerate ~1.5 s at 128 kbit/s but still have less margin than PSRAM |
| HTTPS streams? | Only with ≥60 KB free after the player exists; in practice PSRAM-only |
| `https://lofi.radio/` | **Not a stream** — a 140 KB web page with a JS jukebox of individual MP3s |
| `https://studio.lofigirl.com/projects/medieval-lofi` | **Not a stream** — a web app page (YouTube-backed), 429 to non-browser clients |
| Auto-reconnect | No. A dropped stream reports `stream ended`; press Play again |

---

## 1. What the two placeholders actually are

Measured from the bench host on 2026-11-25 with an HTTP client that follows
redirects (the same check the firmware's decoder effectively makes):

| URL | HTTP result | What it is |
|---|---|---|
| `https://lofi.radio/` | `200 text/html`, 140,217 bytes | A player page. `<audio>` has no `src`; jQuery code builds `songs/<file>.mp3` from a JS array of ~200 titles and plays them one at a time. There is no continuous stream endpoint. |
| `https://lofi.radio/stream` | `404 text/html` | — |
| `https://lofi.radio/radio.mp3` | `404 text/html` | — |
| `https://lofi.radio/songs/Radio.mp3` | `404 text/html` | Track names are full titles (`3 A.M. Radio.mp3`), not `Radio.mp3` |
| `https://studio.lofigirl.com/projects/medieval-lofi` | `429 text/html` (Vercel security checkpoint) | A web-app project page. Even after the challenge it would be an HTML page/YouTube embed, not an audio stream. |

So "add these two as favorites" cannot produce audio. The decoder will connect,
read `Content-Type: text/html`, call `stopSong()` and leave `isRunning()` false;
the console reports **"no audio — the URL is not a playable stream (a web page?)"**.

Working direct streams found in the same test:

| URL | HTTP result | Notes |
|---|---|---|
| `http://stream.laut.fm/lofi` | `200 audio/mpeg` | Redirects once to `lofi.stream.laut.fm/<station>?uuid=…`; plain HTTP, 24/7 |
| `http://streams.ilovemusic.de/iloveradio17.mp3` | `200 audio/mpeg` | Redirects to `ilm.stream12.radiohost.de`, 192 kbps, plain HTTP |
| `http://ice1.somafm.com/groovesalad-128-mp3` | `403 text/html` | Blocked from this network; not used as a default |

A stream URL must be a **direct audio URL** (`http://…/stream.mp3`, `.aac`) or a
playlist file (`.m3u`, `.pls`) that the audio library can parse. A station's
home page is not one.

---

## 2. Why a stream is different from every other playback path

Echoes normally plays SD audio with the radio **off**: `_play_standalone()` calls
`wifi_disable_for_show()` to hand ~40 KB back before the decoder allocates its
I2S DMA and decoder state, unless the strip is small and the heap leaves room
(build 18). A web stream cannot do that — the bytes arrive over Wi-Fi — so the
two biggest consumers have to coexist.

Measured on Echoes V1 with the vendored 8×512 DMA library (builds 13–17; the
build-10 figures were 16×512 and are kept in the memory review):

| State | Free internal heap |
|---|---|
| Wi-Fi + portal, no player | ~95 KB |
| `new Audio()` (8×512 DMA + object) | −33 KB → ~62 KB |
| `connecttohost()` (4.8 KB InBuff + TCP, builds 13–17) | −11 KB → ~51 KB |
| MP3 decoder (nine blocks, 22.7 KB) | → ~28 KB |
| Any TLS handshake (mbedTLS) | −30–40 KB (does not fit) |

> **2026-11-29 — table is the pre-release baseline.** `setup_wifi_mode()` now
> calls `esp_bt_mem_release(ESP_BT_MODE_BTDM)` before bringing Wi-Fi up. The V1
> log measured **178 → 226 KB (+48 KB)** with the largest block unchanged at
> 107 KB; the linker hole is 56,156 B and the BT statics are ~13 KB, so not every
> byte of the reservation becomes heap. With no SD card mounted the decoder ran
> at **91 KB free**; using the documented ~28 KB SD mount cost, a card-present
> unit should sit near 63 KB. The input ring is now 24.0 KB usable (19.2 KB more
> than the 4.8 KB baseline), so expect roughly 6.4 KB less free at the decoder
> than the 17.6 KB step. The console pages are served as generated gzip (~10 KB
> `/`, ~14 KB `/control`) with content-hash ETags, so a page reload is a header
> exchange instead of ~90 KB of HTML.

The **web-stream** input ring is **24,000 B usable** on the PSRAM-less boards
since 2026-11-29: `_ensure_player(true)` calls `setBufsize(1600 * 16, -1)` (25,600
B allocated, 1,600 B reserved tail). That is ~1.5 s at 128 kbit/s and ~1.0 s at
192 kbit/s; the earlier 4.8 KB ring was a 14 KB-heap compromise, and the
intermediate 17.6 KB step was ~1.1 s. SD playback keeps the 4.8 KB ring because a
card read does not need network jitter margin and the show path needs the heap.
The `-1` leaves the PSRAM ring at its default, so Echoes V2 still gets the
library's 300,000 B external buffer; its jitter margin remains the PSRAM
advantage the build-10 note described. The cost is 19.2 KB over the 4.8 KB
baseline; the 2026-11-29 V1 log shows 91 KB free at the decoder without SD with
the 17.6 KB ring, so the 24.0 KB ring leaves roughly 6.4 KB less than that.

That is why the firmware gates on free heap, not PSRAM:

- before `new Audio()`, `< 82 KB` free → refuse;
- after the player exists, `< 52 KB` free → refuse;
- `https://` with `< 60 KB` free → refuse and tell the user to use `http://`.

On V1/N4 the heap can be above the gate and the stream can still stutter or abort
inside lwIP. The console reports the live input-ring free/total bytes, and the
10 s `[AUDIO]` line prints `buf=<filled>/<total>` alongside the heap.

TLS is the second wall: `WiFiClientSecure` costs ~30–40 KB of internal RAM for
the handshake, which no PSRAM-less board has alongside a decoder. The library
calls `setInsecure()`, so certificates are not validated; this is a lab feature,
not a trust boundary.

### 2.1 Field failure, 2026-11-28 — "the stream collapses"

A V1 (no PSRAM, 12 LEDs, console open, AP+STA, build 51) played
`http://stream.laut.fm/lofi` (audio/mpeg, 128 kbit/s stereo, `icy-metaint:
16000`) and the log showed a smaller budget than the bench at every step. The
table in §2 is the builds 13-17 snapshot; the newer bench run is
`gesture-map-v3.md` §6.8:

| Point | Field log (build 51) | Bench, builds 26-28 |
|---|---|---|
| before `new Audio()` | ≈78 KB (derived) | 89-90 KB |
| after the player | 48 KB | 47-56 KB |
| connected (`connecttohost`) | 38 KB | ~47 KB |
| MP3 decoder up | **14 KB** | 18-24 KB |

What follows is not a decode failure. At t=34 s the playhead froze and the
library began printing

```
[E][WiFiClient.cpp:429] write(): fail on fd 50, errno: 11, "No more processes"
```

once a second, while `isRunning()` stayed true and the heap crept from 9 KB to
8 KB. `errno 11` is `EAGAIN` — the socket could not take the bytes.
ESP32-audioI2S tries to recover a lost webstream itself, from inside
`player->loop()` (`lostStreamDetection()` / `httpPrint()`), and it keeps
`m_f_running` true across those attempts. The app therefore has no way to tell a
retrying stream from a playing one: `_radio_poll()`'s `isRunning()` test never
fires, and the retry — which cannot succeed on a socket that is already gone —
repeats once a second. The mask sits silent (in the field run, until the board
was power-cycled; the heap was still drifting down when the log was cut).

The volume and LED changes at t=22 s and t=27 s are the moment the user noticed,
not the cause: both only write NVS and set a value, and the stream was already
running on ~12 KB of headroom. The field unit simply had ~10 KB less than the
bench at the moment it mattered, and the bench itself was running on 18-24 KB —
a margin that has never been comfortable. Nothing in the radio path can create
that RAM; what the firmware can do is stop pretending the stream is alive:

- `_radio_poll()` now watches `getAudioCurrentTime()` and treats 10 s without
  progress as a stall: it logs the stall with its heap, deletes the player (which
  also stops the 1 Hz write storm), and reopens the same station up to **twice**
  with a 2.5 s gap. Continuous playback for 60 s clears the retry budget, and an
  explicit Play resets it. After the last retry the console shows
  `stream stalled — no audio for N s at H KB free; stopped after 2 reconnects`.
- The first **decoded** second prints the real format
  (`rate=44100 ch=2 bits=16`) — the old line printed the library's 16 kHz
  defaults because `isRunning()` is already true right after `connecttohost()` —
  and, below 20 KB free, a `thin headroom` warning that names the number.

The honest fix for the field unit is more headroom: PSRAM (Echoes V2), or a
leaner image on V1 (the levers in `webradio-memory-review.md` §6). The 82/52 KB
gates still cannot tell 14 KB from the bench's 18-24 KB at the point where it
matters, which is why the warning is emitted at the first decoded second, when
the decoder's 22.7 KB has actually been spent.

---

## 3. Firmware behaviour

### 3.1 The play path

1. Console `POST /api/radio/play` with `url=` → handler validates and answers
   `202 {"queued":true}` immediately.
2. `_service_pending_radio()` runs from `run_audio_lightshow()` after the reply
   drains (900 ms), calls `_radio_open()`:
   - `_release_audio()` stops any SD track / lightshow and frees the decoder;
   - `_ensure_player()` rebuilds it against the live heap, with Wi-Fi up;
   - heap/TLS gates run;
   - `player->connecttohost(url)` performs the blocking TCP connect **in the
     main loop**, never in the WebServer handler.
3. `_radio_poll()` runs every 500 ms after `player->loop()`:
   - `audio_eof_stream()` → `stream ended`;
   - the playhead has not moved for 10 s while `isRunning()` is true → `stalled`,
     the player is released and the station is reopened up to twice (§2.1);
   - `!isRunning()` for 6 s after connect → `no audio — …` and the player is
     released so the portal gets its heap back;
   - `audio_showstation()` / `audio_showstreamtitle()` fill the ICY metadata.

The radio is **not** torn down when the stream is paused. Pausing stops feeding
I2S but keeps the TCP connection and buffers, exactly like the SD player.

### 3.2 Interaction with the rest of the firmware

| Area | Behaviour |
|---|---|
| `POST /api/play` (SD) | Stops the radio first (`_play_standalone`), then takes Wi-Fi down when the show needs the heap |
| Click on TOUCH1 while a stream plays | **Advances to the next saved favourite** (`audio_next_favorite()`), N blinks; it queues the open so the handler never blocks. That is the v3 map (`gesture-map-v3.md` §4.1) |
| Hold on TOUCH1 | Pauses the stream (pause-only; a hold on a paused stream is a no-op) |
| 4 s on TOUCH1 | Network/standby state machine, not a radio action |
| `audio_has_track()` | True while a stream is loaded, so an idle click does not start a random show |
| Alarm / standalone show | Stops the radio (`net_restore()` → `_release_audio()` on the way back) |
| Standby | A playing/paused stream keeps the board awake (`audio_is_playing`/`audio_is_paused`) |
| Awake-floor guard | A stream whose rail sags below 3550 mV is suspended like any other source, then the resting sample decides standby vs cutoff (`gesture-map-v3.md` §7.1) |
| LED strip | Generated animations still run from the PCM tap; no `.echoes` show is attached |
| Lightshow | Stopped when the stream opens; radio has no timeline |

> **Button map note (2026-11-27).** This table used to describe the earlier
> two-button map: PROG click = pause/resume, double = reconnect, next/previous =
> logged no-ops. None of that exists in the wall product — the only reachable input
> is TOUCH1 and the map is `gesture-map-v3.md` §4. Do not carry the old rows
> forward.

### 3.3 Limits

- **Bounded auto-reconnect.** A stream that stops advancing its playhead for 10 s
  is released and reopened, at most twice in a row (60 s of continuous playback
  or a manual Play clears the budget). This is a stall recovery, not a
  keep-alive: a station that is simply offline ends on
  `stream stalled — … stopped after 2 reconnects` instead of looping for ever.
- **No station directory, no search.** Favorites are URLs.
- **Favorites are URLs, not names.** A display name would need a second NVS key
  per slot and a second input; the console shows the URL.
- **No authentication.** The radio endpoint mutates audio state, like every
  other mutating endpoint today (see the security section of
  [`wifi-console-evaluation.md`](wifi-console-evaluation.md)).
- **Seeding is one-time.** First boot writes one working stream and the two
  requested test pages into the three slots. Clearing a slot later keeps it
  cleared (`radio/seeded`).

---

## 4. API

| Route | Body | Result |
|---|---|---|
| `GET /api/radio` | — | `{active, paused, starting, url, station, title, error, heap, psram, buf_filled, buf_free, buf_size, favorites:[3]}` |
| `POST /api/radio/play` | `url=<http(s)://…>` | `202` queued, `400` bad/empty URL, `409` Wi-Fi down |
| `POST /api/radio/pause` | — | `{paused:bool}`, `409` when no stream is loaded |
| `POST /api/radio/stop` | — | `{"active":false}` |
| `POST /api/radio/favorite` | `slot=0..2&url=<…>` | Saves; an empty `url` clears the slot |

`GET /api/status` also carries a `radio` object (`active, paused, starting, url,
station, title, error, buf_filled, buf_free, buf_size`) and `last_source`
(`radio`, `show`, or empty) so the console's 3 s status poll stays a single
request. The buffer fields are the decoder's live input ring; they are all zero
when no stream is loaded. The page prints `buf_filled / buf_size` (KB buffered)
and `buf_free`, which is the honest figure — the library default is 8 KB, but
`_ensure_player()` gives a stream 16 × 1600 B (25.6 KB allocated, 24.0 KB usable
after the reserved tail).

The deck's idle **Play** uses `POST /api/play-last`. It starts the remembered
source exactly as the idle click does — the last radio favourite, or a standalone
SD show — and answers `409` when nothing is remembered, so a fresh device does
not start something the user did not choose.

NVS namespace `radio`:

| Key | Value |
|---|---|
| `fav0`, `fav1`, `fav2` | Favorite URLs (strings, empty = unused) |
| `seeded` | `true` once the first-boot defaults were written |

---

## 5. Console

The radio lives inside the main window's **Now Playing** card, in a collapsed
**Internet radio** section, so the five user-facing cards keep their order.
The card's transport is one deck above it:

```
[ << Prev ]  [ Play/Pause ]  [ Stop ]  [ Next >> ]
```

The deck controls whichever source is live. From idle, **Play** starts the last
source the device remembers — the last radio favourite, or a standalone SD show —
and is disabled when nothing has been played yet. **Stop** works for either
source. Prev/Next are enabled only while a card track is playing: a live stream
has no tracks, so switch stations from the favourites list instead.

Opening the radio section shows:

```
Internet radio  [experimental]
Stream URL  [ http://host:8000/stream.mp3 or .m3u        ]
[ Play URL ]
Streaming — ICY station / title, or the last error
1. http://stream.laut.fm/lofi        [Play] [Save here] [×]
2. https://lofi.radio/               [Play] [Save here] [×]
3. https://studio.lofigirl.com/...   [Play] [Save here] [×]
```

The section opens by itself when a stream is active, connecting, or failed, so
the state is not hidden behind a click.

- **Play URL** sends the field's URL; it does **not** set `stopPolling`, because
  the radio stays reachable (the page keeps polling `/api/status` and `/api/radio`).
  It is separate from the deck's Play because that one starts the remembered
  source, not whatever is typed in the field.
- **Save here** stores the current field into that slot; **×** clears it.
- While a stream plays, the status line shows the ICY station and title when the
  server sends them.
- On a PSRAM-less board the line adds the small-buffer warning.

The pages are embedded in `src/services/wifi_portal.h` (no build step), matching
the rest of the console. The radio is on `/`; the maintenance cards are on
`/control`.

---

## 6. Bench test plan

1. Flash `echoes-v2` and open `http://echoes.local`.
2. Click **Play** on slot 1 (`http://stream.laut.fm/lofi`). Expect serial:
   ```
   [RADIO] Opening http://stream.laut.fm/lofi (heap ~62 KB, psram 2048 KB)
   [RADIO] Stream connected (free heap ~51 KB)
   [AUDIO] rate=44100 ch=2 bits=16 running=1 ...
   ```
   Audio should start within a few seconds. `/api/radio` should show
   `active:true`, the station name if the server sends `icy-name`, and the ICY
   title in `title`.
3. Click the deck's **Pause** → audio stops, `paused:true`, connection stays up.
   The deck now reads **Play**; click it to **Resume** the same stream. Press PROG
   on the board: same result.
4. Click **Play** on slot 2 (`https://lofi.radio/`). On a board with less than
   ~60 KB free after the player exists, the TLS gate refuses at once:
   ```
   [RADIO] https needs ~60 KB free, 45 KB available — use an http:// stream
   ```
   If it gets past the gate, the page is rejected within ~6 s as
   `no audio — the URL is not a playable stream (a web page?)`. Slot 3 is the
   same case.
5. Save a direct stream into slot 2, press the deck's **Stop**, reboot, reopen
   the page: the saved URL is still there.
6. On an N4 or V1, repeat step 2 with an `http://` stream. Build 17 played an
   AAC stream on the N4, so expect it to start; record `free heap` from
   `/api/radio` and the serial `[RADIO]`/`[AUDIO]` lines, then listen for
   stutter. The 24.0 KB input ring is the first limit, not a hard refusal; the
   I2S DMA is still 8×512 (93 ms) and is the next lever.

---

## 7. Follow-ups

- **Auto-reconnect** with backoff (3 attempts, then stop) for 24/7 streams.
- **Preset names** (`name0..2`) so a slot reads "LoFi" instead of a URL.
- **A station resolver** is deliberately *not* planned: scraping `lofi.radio`
  would play one file, not a stream, and would rot with the page's JavaScript.
- **HTTP redirect handling** already works inside the library; keep favorites on
  `http://` until a PSRAM board proves HTTPS fits.
- **Token/auth** before this endpoint ships on a LAN-exposed product.

---

## 8. Build note: the 8 MB images did not link

While verifying the radio build, `echoes-v1` and `echoes-v2` failed to link
with `region 'iram0_0_seg' overflowed by 2808 bytes`; the N4 linked. The cause
was unrelated to the radio: the clock code formatted its log lines with
`strftime()`, and newlib's `__strftime` is linked into **IRAM** (2,794 bytes).
The three fixed-format timestamps need no locale-aware formatter, so they now
use `snprintf()`. Every production target builds again.

IRAM headroom was then only **~381 bytes** on `echoes-v1`. The radio code itself
contributes none (its functions are in flash at `0x400d…`, its state in `.bss`).
The 2026-11-26 no-PSRAM board split lifted V1 to **5,128 B free**;
`echoes-v2` measures **340 B free** at build 19, where the next
change that pulls an IRAM-resident library object breaks the 8 MB link. If that happens, look at
`xtensa-esp32-elf-nm -S` for symbols in `0x4008_0000–0x400a_0000` before adding code.

## 9. Files touched

| File | Change |
|---|---|
| `src/services/wifi_portal.h` | radio state, NVS favorites, play/stop/pause/poll, handlers, console card; clock/alarm; `send_P()`; `audio_info()` weak callback; `strftime` → `snprintf` |
| `src/shared/dependencies.h` | `FIRMWARE_BUILD` 9 → 19 |
| `src/shared/constants.h` | `ECHOES_TZ` / `ECHOES_TZ_NAME` defaults |
| `lib/ESP32-audioI2S` | DMA 8×512, the `~Audio()` flush clamp, and the dropped-frame counter behind `drop=` |
| `tools/check_iram.py` | post-link IRAM guard |
| `docs/web-radio.md` | this note |
| `docs/webradio-memory-review.md` | measurements and patch rationale |
