# Marajoara V3 — PCB + mask render

> **Status:** current · verified 2026-11-21 · owner media

Hero render of the final mask with the high-detail PCB assembly seated behind it.

> **State (2026-11-21):** recovered after this folder was trimmed. What is here now is
> `pcb-mask-hero.jpg`, `mask_wood_final.png`, `hero_anim.blend`, `anim_final_1080p.mp4`,
> `blender-mcp.cordis.yml` and `build_anim.py`. `pcb-mask-hero.png`, the frame sequences and
> `hero_v2.blend` named below are no longer in the repo. `Assembly_HIGH.step` is back in
> `Hardware/PCBs/Marajoara_V3/`, so `build_anim.py` can run again.

| File | What it is |
|---|---|
| `pcb-mask-hero.png` | 1800 × 1350, 128 samples, Cycles/OptiX |
| `pcb-mask-hero.jpg` | 1600 × 1200 JPEG for the README |
| `hero_v2.blend` | Blender 5.3 scene, camera `C`, lights `Key`/`Fill`/`Rim`/`Top` |
| `blender-mcp.cordis.yml` | DSH overlay that adds BlenderMCP as `mcp__blender__*` tools |

## Sources

- Mask: `Hardware/Printed parts/Mask_STL/Mask-v3.stl` — 381,932 tris, 270 × 223 × 79 mm, placeholder PCB removed.
- PCB: `Hardware/PCBs/Marajoara_V3/Assembly_HIGH.step` — 1,760 solids, 68 products: main board, all three LED strips (`Top_6`, `Mid_2`, `Bottom_8`) and the eye LEDs.
- The STEP is tessellated to GLB with `cascadio` (0.12 mm linear / 0.5 rad angular) and imported natively by Blender.

## Scene notes

- The board is one hierarchy under the glTF `Assembly` empty — **not** under an object named `BoardRoot`. Moving an empty with no children silently does nothing; that was the original offset bug. Move `Assembly` (or parent it first).
- Seating offset applied to the raw CAD position: **−30 mm X, +79 mm Y**. Y clears the 79 mm mask shell; the right half of the board stays visible.
- Board materials are re-graded after import. The STEP carries no useful PBR data:
  - `mat_28` bare FR4
  - `mat_6` blue soldermask
  - `mat_25` copper
  - `mat_26` pads
  - everything else by colour heuristic (gold/silver → metal, white/beige → dielectric)
- Mask: warm ivory, subtle noise bump at 140 cycles for the printed-resin surface, smooth-by-angle 32°.
- Compositing: black void, no floor. The earlier floor pass produced a distracting lit band behind the parts.
- Blender 5.3 has no native STEP import and no VRML importer; the GLB route is the workaround.

## Not in this render

- The ten spikes and clamps. `spikes.stl` is a print-layout grid, not an assembled set, and the ten cones differ in length (90–104 mm). They need either an assembled spikes file or a mapping of which length goes to which of the ten side ports.

## Open in Blender

```powershell
& 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe' 'Media\renders\hero_v2.blend'
```

The camera is `C`; press Numpad 0 to look through it, F12 to render.

## Live Blender over MCP

`mcp-for-blender` (the current name of BlenderMCP) runs a socket server inside Blender and an MCP server that DSH can spawn.

1. Install uv, then the addon:

   ```powershell
   winget install --id=astral-sh.uv -e
   uvx mcp-for-blender install-addon
   ```

2. In Blender: **Edit → Preferences → Add-ons**, enable **Interface: MCP for Blender**. Hover the mouse over the **3D Viewport** (the main cube/grid area, not Preferences), press `N`, choose the **MCP for Blender** tab on the right edge, then click **Connect to MCP server** (port 9876).

3. Restart the DSH Web profile with the bundled overlay:

   ```powershell
   dsh web --patch "C:\Github\Echoes of Termina\Media\renders\blender-mcp.cordis.yml"
   ```

4. In a new DSH session the tools appear as `mcp__blender__get_scene_info`, `mcp__blender__execute_blender_code`, `mcp__blender__look`, and so on. Try: “Use `mcp__blender__get_scene_info` on the open file.”

The overlay already points at the WinGet `uvx.exe` and redirects `UV_CACHE_DIR`, `UV_TOOL_DIR`, and `UV_PYTHON_INSTALL_DIR` into `.uv-*` folders in the repo, because `uvx` is not on DSH's PATH and its default cache under `%LOCALAPPDATA%` can be write-protected. `--python 3.14` uses the system interpreter instead of downloading one. `TEMP`, `TMP`, and `TMPDIR` point at `.tmp` so the MCP server’s `look` tool can capture viewport images instead of failing with `No usable temporary directory`.

Verify the Blender side before restarting DSH:

```powershell
Test-NetConnection 127.0.0.1 -Port 9876
```

`TcpTestSucceeded : True` means the addon is listening.

Security: `execute_blender_code` runs arbitrary Python inside Blender. The addon has no authentication — keep it on `localhost`. `BLENDER_MCP_SAFE_MODE=1` blocks file/network access at the cost of some workflow features.
