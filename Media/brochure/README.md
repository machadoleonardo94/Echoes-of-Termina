# Product brochure — asset index

> **Status:** current · verified 2026-12-10 · owner media

Where the brochure artwork comes from. Only `anim_final_poster.png` is kept here; everything else
stays at its one home in the repository and the layout reads it from there.

| Brochure asset | Source of truth | How to reproduce |
|---|---|---|
| `anim_final_poster.png` | poster frame of the mask animation — scene `Media/renders/hero_anim.blend`, script `Media/renders/build_anim.py` | render in Blender 5.3 (the mp4 counterpart is `Media/renders/anim_final_1080p.mp4`) and export a 1920 × 1080 frame |
| PCB + mask hero | `Media/renders/pcb-mask-hero.jpg` | re-render from `Hardware/PCBs/Marajoara_V3/Assembly_HIGH.step` + `Hardware/Printed parts/Mask_STL/Mask-v3.3mf`; procedure and seating offsets in `Media/renders/README.md` |
| PCB + mask render | `Media/pcb-and-mask-render.jpg` | same render; this is the copy the root README uses |
| Pack count figure | `Hardware/Simulation/marajoara_v3_power/results/fig9_packs.png` | `python Hardware/Simulation/tools/make_packs_figure.py` |
| Efficiency curves | `Hardware/Simulation/marajoara_v3_power/results/fig10_efficiency_curves.png` | `python Hardware/Simulation/tools/make_efficiency_curves.py` |
| Lit mask photo | `Media/photo_2026-11-20_22-12-55.jpg` | photo, not generated |

## Other material the brochure uses

| What | Where |
|---|---|
| Mask photos (back with speakers, back with the V2 board, faceplate CAD) | `Media/photo_2026-11-20_22-13-03.jpg`, `-07.jpg`, `-19.jpg` |
| Devkit board trace animation | `Media/Echoes_of_Termina-trace-16x9.mp4`, `…poster.png` |
| Board drawings for print | `Hardware/PCBs/Marajoara_V3/Marajoara_V3.pdf` |
| Capability, pinout and production text | `Hardware/PCBs/Marajoara_V3/Docs/` |
| The rest of the simulation figures (fig1–fig11) | `Hardware/Simulation/marajoara_v3_power/results/` |

## Keeping it consistent

- The layout points at the paths above, not at copies in this folder. If a source moves, update this
  table and the layout in the same change.
- `Media/renders/anim_final_1080p.mp4` and the `.blend` scenes are local keepsakes, not tracked in Git; if
  they are missing, re-render from `Media/renders/hero_anim.blend` with `Media/renders/build_anim.py`.
- The two Simulation figures are generated — change the script, never the PNG.
- Any number quoted in brochure copy should come from `Hardware/PCBs/Marajoara_V3/Docs/CAPABILITIES.md`
  or `…/Docs/Production review.md`, not from the figures alone.
