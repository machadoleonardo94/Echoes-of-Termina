# Product brochure — asset index

Where the artwork in this folder comes from. Every image here is a **copy**: edit the source and
re-copy, never retouch the copy — the filenames are the layout contract.

| Brochure file | Source of truth | How to regenerate |
|---|---|---|
| `anim_final_poster.png` | poster frame of the mask animation — scene `Renders/hero_anim.blend`, script `Renders/build_anim.py` | render in Blender 5.3 (the mp4 counterpart is `Renders/anim_final_1080p.mp4`) and export a 1920 × 1080 frame |
| `pcb-mask-hero.jpg` | `Renders/pcb-mask-hero.jpg` — byte-identical | re-render from `Hardware/PCBs/Marajoara_V3/Assembly_HIGH.step` + `Hardware/Printed parts/Mask_STL/Mask-v3.3mf`; the procedure and seating offsets are in `Renders/README.md` |
| `pcb-and-mask-render.jpg` | `Media/pcb-and-mask-render.jpg` — tracked, byte-identical | same render; the tracked copy is the one the root README uses |
| `fig9_packs.png` | `Simulation/marajoara_v3_power/results/fig9_packs.png` — byte-identical | `python Simulation/tools/make_packs_figure.py` |
| `fig10_efficiency_curves.png` | `Simulation/marajoara_v3_power/results/fig10_efficiency_curves.png` — byte-identical | `python Simulation/tools/make_efficiency_curves.py` |
| `photo_2026-11-20_22-12-55.jpg` | `Media/photo_2026-11-20_22-12-55.jpg` — byte-identical | photo of the lit mask, not generated |

## Useful material that is not copied here

| What | Where |
|---|---|
| Mask photos (back with speakers, back with the V2 board, faceplate CAD) | `Media/photo_2026-11-20_22-13-03.jpg`, `-07.jpg`, `-19.jpg` |
| Devkit board trace animation | `Media/Echoes_of_Termina-trace-16x9.mp4`, `…poster.png` |
| Board drawings for print | `Hardware/PCBs/Marajoara_V3/Marajoara_V3.pdf` |
| Capability, pinout and production text | `Hardware/PCBs/Marajoara_V3/Docs/` |
| The rest of the simulation figures (fig1–fig11) | `Simulation/marajoara_v3_power/results/` |

## Keeping it consistent

- Regenerating a source means overwriting the copy here under the same name, so the layout keeps its
  links.
- `Renders/anim_final_1080p.mp4` and the `.blend` scenes are local keepsakes, not tracked in Git; if
  they are missing, re-render from `Renders/hero_anim.blend` with `Renders/build_anim.py`.
- The two Simulation figures are generated — change the script, never the PNG.
- Any number quoted in brochure copy should come from `Hardware/PCBs/Marajoara_V3/Docs/CAPABILITIES.md`
  or `…/Docs/Production review.md`, not from the figures alone.
