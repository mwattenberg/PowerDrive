# Konnect feature request: a render/preview tool for library symbols

**Status:** local note, not yet filed upstream. Revisit after the announced
v0.3 release — re-test whether this gap still exists before writing a PR.

## Summary

Konnect's `library` toolset can create, delete, and inspect symbols
(`create_symbol`, `delete_symbol`, `get_symbol_info`), but there is no way to
*see* a symbol as a rendered image before it gets placed on a schematic. Every
edit is coordinates in, coordinates out — the only way to judge whether pin
spacing, grouping, or overall layout actually reads well to a human is to
place it in a schematic (or worse, wait for the user to look at it in KiCad
and report back).

This is a real gap, not just a "text interfaces are inherently blind"
problem: the schematic side of Konnect already solved this exact issue with
`get_schematic_view` (renders a full `.kicad_sch` to PNG) and
`open_schematic_viewer` (live auto-refreshing SVG view). Library symbols have
no equivalent.

## Concrete failure case that prompted this note

While iterating on the `PSOC_C3_M5_64LQFP` MCU symbol (`PowerDrive.kicad_sym`)
in this session:

1. Widened the analog pin (`AN_A*`/`AN_B*`) spacing from 2.54mm to 3.81mm
   pitch by recomputing pin y-coordinates and calling `delete_symbol` +
   `create_symbol`.
2. Added an extra 3.81mm gap between the `AN_A` and `AN_B` groups the same
   way.
3. User feedback: *"the symbol is not very good... you still struggle with
   spatial reasoning and readability as a human would... I suppose you are
   just looking at numbers from the MCP."*
4. Had to revert both changes back to the original layout from memory of an
   earlier `get_symbol_info` call — no way to have caught the readability
   problem myself before the user did.

Every one of those edits round-tripped through raw pin-coordinate JSON with
zero visual feedback in between. A render step would not have guaranteed a
*good-looking* result (that still needs human/design judgement), but it would
have let me catch obviously bad spacing, overlapping labels, or inconsistent
grouping myself instead of shipping it blind.

## Is this technically feasible? Would KiCad's IPC support it?

Almost certainly yes, and there's already a working precedent inside Konnect
itself:

- `get_schematic_view` renders a `.kicad_sch` to PNG — this is very likely
  implemented via `kicad-cli sch export svg` (or similar) run headless, not
  through the live IPC session. That's proof the rendering pipeline is
  reachable outside the GUI already.
- KiCad's own Symbol Editor has a native **File → Export → Symbol as SVG**
  function, so the renderer for a standalone symbol (not embedded in a
  schematic) already exists in KiCad's codebase. The open question is just
  whether `kicad-cli sym export svg <library> --symbol <name>` exists yet, or
  needs to be added upstream. Worth checking after v0.3, since the developer
  says it addresses "a lot of issues we've had previously" — it's plausible
  this is already covered.
- **Fallback that needs no KiCad call at all:** `get_symbol_info` already
  returns exact pin coordinates, names, types, and the body rectangle for
  every unit. Konnect could synthesize an SVG directly from that same data —
  no `kicad-cli` dependency, no IPC round-trip, just draw what the tool
  already knows. This would be simpler to add than a new `kicad-cli` export
  path and guarantees the preview matches the actual stored geometry exactly
  (same source of truth).

## Proposed tool

```
render_symbol_view(lib_id: str, unit: int | None = None) -> PNG (base64 or file path)
```

- Mirrors `get_schematic_view`'s existing signature/return shape for
  consistency.
- `unit` optional, for multi-unit symbols (render one unit at a time, or all
  units tiled if omitted).
- Belongs in the `library` toolset alongside `get_symbol_info`.

## Workflow this would enable

Same shape as the schematic-editing loop that already works well:

1. `create_symbol` / edit pins as today.
2. `render_symbol_view(lib_id)` → PNG.
3. Read/view the image (same mechanism already used for schematic
   screenshots) and actually judge spacing/grouping before calling it done.
4. Iterate silently — adjust pins, re-render — *before* touching the placed
   schematic instance or asking the user to eyeball it in KiCad.
5. Only place/update the schematic instance once the rendered symbol looks
   right.

This closes the exact loop that was missing today: catching "this reads
badly" myself, rather than the user catching it after the fact.

## Next steps

- Wait for v0.3.
- Re-test: does `get_symbol_info` + a symbol placed via `create_symbol` now
  have any render/preview path? Check `kicad-cli sym export` support
  directly.
- If still missing, file a PR (or upstream issue first, matching the pattern
  used for [`konnect-replace_component-bug.md`](konnect-replace_component-bug.md))
  proposing the synthetic-SVG-from-`get_symbol_info` approach as the
  lowest-effort fix, with the native `kicad-cli` export as the more "correct"
  longer-term option if it doesn't already exist.
