# PowerDrive — Design Folder

Design documentation for the PowerDrive board. These documents are written **before** the
schematic and are the single source of truth that the schematic must match.

Read in order:

| File | Phase | Contents |
|---|---|---|
| [00_requirements.md](00_requirements.md) | 0 — Intent | What the board is, its electrical envelope, fixed decisions, open questions |
| [01_architecture.md](01_architecture.md) | 1 — Architecture | Block diagram, sheet tree, per-sheet interface tables, global net list |
| [02_design_calculations.md](02_design_calculations.md) | 2 — Calculations | The complete list of numbers that must be computed, with status |
| `03_bom_candidates.md` | 3 — Part selection | *(not yet written)* |

Workflow rules for this folder live in the `kicad-design-workflow` skill. No KiCAD interaction
happens for Phases 0–3; markdown and Python only.

## Status

- Phase 0: drafted — **blocked items exist**, see open questions in `00_requirements.md`.
- Phase 1: drafted — architecture proposed, interfaces defined, awaiting review.
- Phase 2: scoped only — the calculation list exists, none of the numbers are computed yet.
- Phases 3–5: not started.
