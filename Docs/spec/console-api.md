# Wi-Fi console — HTTP routes

> **Status:** current · verified 2026-12-15 · owner firmware

The console is served from the board's own access point (`192.168.4.1`) and from
`echoes.local` once a station address exists. The routes below are registered in
[`Firmware/echoes_of_termina/src/services/wifi_portal.h`](../../Firmware/echoes_of_termina/src/services/wifi_portal.h),
which is authoritative; this table is a reading aid, checked against it on 2026-12-15.
`/` and `/control` serve the console pages, everything else answers JSON.

| Route | Purpose |
|---|---|
| `GET /api/status`, `/api/files`, `/api/info`, `/api/firmware` | state, root-aware directory listing, identity, staged image |
| `POST /api/play`, `/api/play-last`, `/api/stop`, `/api/pause`, `/api/next`, `/api/prev` | transport; from idle, Play repeats the remembered source |
| `POST /api/volume`, `/api/leds`, `/api/leds/test`, `/api/leds/layout-test` | volume (NVS), strip count/brightness/current budget/animation/layout, the two test overlays |
| `GET /api/radio`, `POST /api/radio/play`, `/api/radio/pause`, `/api/radio/stop`, `/api/radio/favorite` | web radio |
| `GET /api/net`, `POST /api/net/slot`, `/api/net/forget`, `/api/net/connect`, `/api/net/ap`, `/api/net/scan`, `/api/net/radio` | network card: saved networks, scan, hotspot, and how long the radio stays on (`hold=save`, `playing` or `always`; `GET /api/net` reports it as `radio_hold`) |
| `POST /api/mode`, `/api/power/sleep`, `/api/power/off`, `/api/reboot` | mode switch (restarts), quiet sleep, latch off (409 while an alarm is armed; `force=1` overrides), reboot |
| `GET /api/clock`, `POST /api/clock/sync`, `/api/clock/set`, `GET /api/alarm/sources`, `POST /api/alarm`, `/api/alarm/test`, `/api/alarm/volume` | clock (NTP or manual) and alarm |
| `GET/POST /api/logs`, `POST /api/logs/erase` | telemetry log state/toggle, erase |
| `POST /api/upload`, `/api/download`, `/api/delete`, `/api/rmdir`, `/api/mkdir`, `/api/rename` | file management from `/`; rename also moves between folders |
| `POST /api/stage-firmware`, `/api/firmware/apply`, `/api/firmware/force` | staged image, apply, and force recovery on every staging board |
| `POST /api/cue`, `GET/POST /api/sounds`, `POST /api/sdbench`, `GET/POST /api/stress` | bench tools: one cue, voice packs, SD throughput, power ramps |

How the pages are built and served is in
[`Firmware/echoes_of_termina/web/README.md`](../../Firmware/echoes_of_termina/web/README.md);
the update flow behind `/api/stage-firmware` is in
[`firmware-update.md`](../../Firmware/echoes_of_termina/docs/firmware-update.md).
