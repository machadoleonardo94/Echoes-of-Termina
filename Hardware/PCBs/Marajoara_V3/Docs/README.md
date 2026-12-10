# Marajoara V3 — design documents

> **Status:** current · verified 2026-11-21 · owner hardware

Everything here describes the mask board as built. Read them in this order:

| File | What it is | Status |
|---|---|---|
| [`CAPABILITIES.md`](CAPABILITIES.md) | What the board can do — rails, power budget, timing, failure modes, and the verify-after-layout checklist (§16) | current, re-checked 2026-11-20 |
| [`Production review.md`](Production%20review.md) | The pre-ship review — scope, pin budget, pinout discrepancies, microphone, layout state, production checklist | current; counts and pin table refreshed 2026-11-20 |
| [`notes-2026-11-17-review.md`](notes-2026-11-17-review.md) | Schematic review, decision by decision | historical snapshot (2026-11-17) |
| [`notes-2026-11-18-layout.md`](notes-2026-11-18-layout.md) | Routed-board review — copper, placement, DRC, and what needs a bench | historical snapshot (2026-11-18) |
| [`PINOUT.md`](PINOUT.md) | The pin-budget argument, written before routing | historical; superseded by `Production review.md` §2–§3 |
| `Marajoara_V3-hardware-capabilities.pdf` | Rendered copy of `CAPABILITIES.md` | generated — **predates the 2026-11-20 edits**, re-render |
| `Marajoara_V3-production-review.pdf` | Rendered copy of `Production review.md` | generated — **predates the 2026-11-20 edits**, re-render |

The board files are `../Marajoara_V3.kicad_pcb` / `../Marajoara_V3.kicad_sch`; fabrication outputs are
in `../production/`.
