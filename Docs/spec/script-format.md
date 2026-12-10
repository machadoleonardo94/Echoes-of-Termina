# The `.echoes` script format

> **Status:** current · verified 2026-12-10 · owner docs

One command per line, absolute timestamps against the audio file, LED addresses given
as `*` (all), a range `7-8`, or a list `4,11`:

```
0:07.226  SET  150 150 0        4,11   # set a colour now
0:07.327  FADE 150 150 0 80     4,11   # decay it, 80 % brightness lost per second
0:13.599  RAMP 0:03 0 0 255 255 0 0 *  # blue to yellow over three seconds
```

`SET` writes a colour, `FADE` decays it at a rate, `RAMP` interpolates between a
start and an end colour across a duration. Fades are time-based rather than
frame-based, so a strip of any length animates at the same speed.

A project file keeps one `[TrackName]` section per track, and a track may carry a
human label after its header — shown in the editor's track selector, and ignored by
the firmware (which skips `[...]` lines entirely):

```
[Slot 4] Column + Eyes (Drums)
# Imported from notes.mid
# Mask sector: Column + Eyes
# Instrument: Drums

0:04.032  FADE 32 96 224 99  9-12
```

`SET`, `FADE` and `RAMP` are the only command words the decoder accepts; it is
[`Firmware/echoes_of_termina/src/services/lightshow.h`](../../Firmware/echoes_of_termina/src/services/lightshow.h).
A file whose lines are not time-sorted is rejected at load rather than played as a burst.
