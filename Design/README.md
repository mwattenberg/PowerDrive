# PowerDrive — Design Folder

Design documentation for the PowerDrive board. These documents are written **before** the
schematic and are the single source of truth that the schematic must match.

Read in order:

| File | Phase | Contents |
|---|---|---|
| [00_requirements.md](00_requirements.md) | 0 — Intent | What the board is, its electrical envelope, fixed decisions, open questions |
| [01_architecture.md](01_architecture.md) | 1 — Architecture | Block diagram, sheet tree, per-sheet interface tables, global net list |
| [02_design_calculations.md](02_design_calculations.md) | 2 — Calculations | The complete list of numbers that must be computed, with status |
| [03_bom_candidates.md](03_bom_candidates.md) | 3 — Part selection | Real parts picked for Q7, half-bridge FETs, gate driver, current sensor, input connector |

Datasheets for selected parts live in [`Datasheets/`](Datasheets/). Workflow rules for this
folder live in the `kicad-design-workflow` skill. No KiCAD interaction happens for Phases 0–3;
markdown and Python only.

## Status

- Phase 0: drafted — **blocked items exist**, see open questions in `00_requirements.md`.
- Phase 1: drafted — architecture proposed, interfaces defined, awaiting review.
- Phase 2: scoped only — the calculation list exists, none of the numbers are computed yet.
- Phase 3: **in progress** — Q7, half-bridge FET, gate driver, TMR sensor, and input connector
  candidates selected; several still open (buck IC, TVS, fuse, passives, MCU exact part number).
  **None of these are locked** — they depend on Phase 2 calculations that haven't run yet,
  most critically OQ-01 (actual phase current) and the 80 V-vs-60 V-bus margin check (A8).
- Phases 4–5: not started.
