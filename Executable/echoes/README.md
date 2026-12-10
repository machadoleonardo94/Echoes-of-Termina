# Echoes — desktop editor

> **Status:** current · verified 2026-12-10 · owner desktop

`Executable/echoes/` is a PySide6 application. You give it an MP3, it plays the track
while you place animations on the LED map, and it uploads the finished project to the
board over the portal — no cable, no card swap.

![Editor — Lost Woods project](../../Media/editor-lost-woods.jpg)

- LED canvas: the mask layout is loaded from DXF artwork in `assets/`, so redrawing
  the artwork moves the zones instead of requiring code changes. The default board is
  the 28-zone Majora mask; a plain strip is just a different layout.
- Script editor and command toolbox: add `SET`/`FADE`/`RAMP` at the current playhead
  with a click, with a timestamp readout driving the write position.
- Note highway and envelope views for timing against the music.
- Importers: Clone Hero `.chart` and MIDI, both mapped onto the LED ring so a chart
  becomes a lightshow without hand-authoring.
- Spectrum analyser window (also standalone via `Run Spectrum.bat`) for picking
  frequencies before deciding where an animation lives.
- Track slots, mixdown of multiple audio stems to one MP3, macro hotkeys, metadata
  (`song.ini`), and a hardware-version converter that remaps LED numbering between
  board revisions.
- Device panel: mDNS discovery of `echoes.local`, file browser, upload, and remote
  play/pause.

Requirements: Python 3.10+ with PySide6 (installed automatically on first run) and
`ffmpeg` on `PATH` if the source audio is not already MP3. Launch with `Run Echoes.bat`.

![Standalone FFT spectrum analyser](../../Media/spectrum-analyser.jpg)

## The importer's track labels

An importer is included for translating .chart and .midi files used in Clone Hero
projects. It composes the label as `zone (instrument)` — "Column + Eyes" + MIDI track
`PART DRUMS` → `Column + Eyes (Drums)` (the `PART ` prefix is dropped and shouting names
are title-cased; a bare `.chart` section such as `ExpertSingle` contributes no
instrument) — and writes `# Mask sector:` / `# Instrument:` comments into the body so the
saved project documents where the track came from. The track selector shows the label
alone (falling back to the stored section name for unlabelled tracks), and Script
Properties labels its rows *Track 1..N* and lets you edit each label, whose field shows
the full `zone (instrument)` text. Merged mask exports carry no headers, so labels never
reach the board.

![Importer — Template](../../Media/Importer-from-Clone-Hero.jpg)
