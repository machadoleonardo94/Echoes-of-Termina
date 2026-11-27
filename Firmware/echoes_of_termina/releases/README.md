# Firmware releases (generated)

This folder is the publishable side of the console's **Check for updates**
button and the version-control point for build-numbered images. It is written by:

```powershell
python tools/collect_firmware.py
```

The collector runs `pio run` for the selected environments first. If `.pio/build`
already has the images and you do not want an incremental rebuild:

```powershell
python tools/collect_firmware.py --no-build
```

Layout (build 20 example):

```text
releases/
├── Echoes_V1_N8_B20.bin
├── Echoes_V1_N4_B20.bin
├── Echoes_V1_N16_B20.bin
├── Echoes_V2_N8_B20.bin
├── Marajoara_V3_N8R2_B20.bin
├── latest.json
└── SHA256SUMS.txt
```

The build number is part of the filename, so an older build is never confused
with a newer one. The script leaves old files in place; `latest.json` is the only
mutable pointer. It writes to `releases/` when that folder exists; pass
`--out firmware` if you want a literal `firmware/` folder instead.

Rules:

- Do not hand-edit these files; re-run the collector so the hashes and build
  number match the binaries.
- `latest.json` uses absolute `file` URLs based on `--base-url` (default:
  the R2 `Echoes/` prefix). The default manifest URL in `platformio.ini` points
  at `…/Echoes/latest.json`.
- `latest.json` must not list an image whose `.bin` has not been uploaded. If only
  some boards are shipping, generate a subset with `--env` (for example
  `--env echoes-v1`) rather than publishing a manifest with dead links.
- Upload the generated files to the R2 prefix, then upload
  `latest.json` **last** so a half-uploaded release is never announced. Cache
  `latest.json` briefly (`no-cache` or 60 s) and the `B<build>` binaries
  immutably (`public, max-age=31536000, immutable`).
- Keep old build files. The `B<build>` suffix is the version control; deleting
  them removes the ability to roll back by hand.
- Use `--production-only` to omit the N4 development target from the public
  catalog. N4 is UART-only; its image is app-only and is not a user Wi-Fi update.
- `--build` is the default; `--no-build` exports already-built `.pio/build`
  images (it assumes they were built with the current `platformio.ini`).
  `--dry-run` shows the build command and filenames without writing.
- The host must send `Access-Control-Allow-Origin` for the browser at
  `http://echoes.local`. For R2, set `AllowedOrigins: ["*"]`,
  `AllowedMethods: ["GET","HEAD"]` and `AllowedHeaders: ["*"]`; for a laptop
  bench, `python tools/serve_firmware.py` adds the header.
- `r2.dev` is a development endpoint and is rate-limited. Move to an R2 custom
  domain before the fleet grows.

Current default:

```text
https://pub-758fbb0c0c8d4b1aba2a21dd83aa909e.r2.dev/Echoes/latest.json
```

If the release prefix changes, pass `--base-url` to the collector **and** update
`ECHOES_UPDATE_MANIFEST_URL` in `platformio.ini` (or override the URL in the
console; it is stored in `localStorage`).

`tools/make_firmware_manifest.py` remains available for the older versioned
folder layout (`<version>/<board>/firmware.bin`) used by some static hosts. The
flat collector above is the current R2 workflow.

See [`../docs/firmware-update.md`](../docs/firmware-update.md) for the full flow,
manifest schema and release checklist.
