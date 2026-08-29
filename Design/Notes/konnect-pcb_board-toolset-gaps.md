# Konnect issues: `pcb_board` / `library` toolset gaps found while laying out the board outline

**Status:** local note, not yet filed upstream. Revisit after the announced
v0.3 release — re-test whether each gap still exists before writing a PR,
same plan as [`konnect-symbol-preview-feature-request.md`](konnect-symbol-preview-feature-request.md).

Three separate issues surfaced in one session while building the NEMA17
board outline (`PowerDrive.kicad_pcb`). Grouping them here since they were
found together, but they're independent bugs in different tools.

## 1. `add_board_outline`'s `corner_radius` parameter is silently ignored

### Repro
```
add_board_outline(board=..., x1=0, y1=0, x2=42.3, y2=66.3, corner_radius=3)
```
Tool call succeeds, reports the correct `width`/`height`/`x1`/`y1`/`x2`/`y2`
back — but the actual `Edge.Cuts` geometry written to the `.kicad_pcb` file
is a plain sharp-cornered rectangle: 4 `gr_line` segments corner-to-corner,
zero `gr_arc` entries. No error, no indication the radius was dropped.

### Workaround used this session
Built the rounded outline by hand: trimmed each straight edge back by the
radius on both ends, and inserted a `gr_arc` (`start`/`mid`/`end`, computed
at the 45°-point of each 90° corner sweep) connecting each pair of trimmed
edges. Verified via raw paren-balance check + `get_board_extents` rather
than trusting the tool's return value, given issue #2 below.

### Suggested fix
Either implement the radius (convert to the same trimmed-line + arc geometry
described above) or drop the parameter from the schema entirely until it's
implemented — right now it silently promises a feature it doesn't deliver,
which is worse than not having the parameter at all.

## 2. `save_project` fails with an IPC handler error, but `add_mounting_hole` persists anyway

### Repro
```
add_mounting_hole(board=..., reference="H1", x=36.65, y=5.65, drill_diameter=3.2)
add_mounting_hole(board=..., reference="H2", x=5.65, y=36.65, drill_diameter=3.2)
save_project()
```
`save_project` throws:
```
KiCad IPC error: no handler available for request of type
kiapi.common.commands.GetOpenDocuments (AS_UNHANDLED)
```
On the *first* attempt this session, the two mounting holes never appeared
in the file at all afterward (confirmed by direct grep on the saved
`.kicad_pcb` — no `MountingHole` footprint entries, despite both tool calls
reporting `"success"`-shaped output). On a *second* attempt (same calls,
`save_project` erroring the same way), the holes **did** land in the file.
Inconsistent — looks like `add_mounting_hole` sometimes writes straight to
disk itself (independent of the broken `save_project`/IPC path) and
sometimes doesn't, and there's no way to tell which happened from the tool's
return value alone.

### Workaround used this session
Never trust `add_mounting_hole`'s (or any board-editing tool's) return value
as confirmation of persistence. After any board edit, independently verify
against the actual file — `grep`/`Read` the `.kicad_pcb`, or
`get_board_extents(source: "file")` — before proceeding or reporting success
to the user.

### Suggested fix
Implement the `GetOpenDocuments` IPC handler `save_project` depends on. Also
worth auditing whether `add_mounting_hole` (and other board tools) write
directly to the file as a fallback when IPC isn't fully available — if so,
that's actually reasonable behavior, but it should be surfaced in the return
value (e.g. `"persisted_via": "direct_file" | "ipc"`) instead of silently
either working or not.

## 3. Konnect tools intermittently vanish from the tool registry mid-session

### Repro
Not narrowed to a specific trigger. Observed repeatedly this session: a
`mcp__konnect__*` tool that worked moments earlier (e.g. `create_footprint`,
`edit_footprint_pad`, `create_symbol`, `delete_symbol`) suddenly fails with:
```
Error: No such tool available: mcp__konnect__create_footprint
```
`list_toolboxes` at that point shows the relevant toolset (e.g. `library`)
as `loaded: false` again, despite having been explicitly loaded earlier in
the same session. Calling `load_toolset(name)` again immediately fixes it —
the tool works normally right after. This happened at least three separate
times in one session, each time recovered by the same
`load_toolset`-and-retry sequence.

### Workaround used this session
Whenever a previously-working `mcp__konnect__*` tool call fails with
`"No such tool available"`, call `list_toolboxes()` to confirm the owning
toolset dropped back to `loaded: false`, `load_toolset(name)` to restore it,
and retry the original call.

### Suggested fix
Investigate why `library` (and possibly other toolsets) silently unload
mid-session without any explicit `unload_toolset` call from this side —
looks like a server-side connection reset that resets loaded-toolset state
without informing the client, rather than a client-side issue.

## 4. `add_layer` corrupts the `(layers ...)` table — not just a no-op, an active break

### Repro
```
add_layer(board=..., layer_name="In1.Cu", layer_type="power")
add_layer(board=..., layer_name="In2.Cu", layer_type="power")
```
Both calls report clean success (`{"added_layer": "In1.Cu", "id": 1, "type":
"power"}`, then the same shape for In2.Cu also with `"id": 1`). The file on
disk afterward:
```
(layers
    (0 "F.Cu" signal
    (1 "In1.Cu" power
    (1 "In2.Cu" power)))
    (2 "B.Cu" signal)
    ...
```
Two separate faults in one write: (a) the new entries were nested *inside*
`F.Cu`'s s-expression instead of appended as siblings, breaking the layer
table structurally; (b) both new layers were assigned id `1`, which was
already in use by `F.Mask` — a straight duplicate-ID collision even ignoring
the nesting bug. Also notable: the inserted lines used 4-space indentation
instead of the tabs used everywhere else in the file, suggesting this write
path goes through yet another formatter than the rest of the board tools
(consistent with the indentation-signature pattern noted previously for
library-file edits vs. schematic edits).

This is a step beyond the `corner_radius` no-op above — that one just didn't
do what it promised; this one actively damages a previously-valid file.
Anyone trusting the tool's return value (as opposed to independently
verifying the file, per issue #2's lesson) would ship a broken `.kicad_pcb`
without any error signal.

### Workaround used this session
Hand-fixed via direct file edit: rewrote the 4 copper layer entries as flat
siblings with the correct KiCad ID scheme for this file (even IDs in
ascending stackup order — `F.Cu`=0, then +2 per additional copper layer,
`B.Cu` always the highest even ID: `In1.Cu`=2, `In2.Cu`=4, `B.Cu`=6 for this
4-layer board), then verified paren-balance across the whole file before
proceeding.

### Suggested fix
Same class of bug as #1/#2: whatever serializer `add_layer` uses isn't
correctly appending to the existing sibling list, and isn't computing a
correct/unique layer ID (looks like it may be hardcoding `id: 1` rather than
deriving the next available even copper-layer ID from the current table).
Given this one is a corruption rather than a no-op, this should probably be
the highest-priority of the four to fix or disable upstream.

## Next steps

- Wait for v0.3.
- Re-test all three independently: (1) does `corner_radius` produce arcs
  now, (2) does `save_project` succeed and is persistence reliable and
  reported accurately, (3) do toolsets stay loaded for the duration of a
  session.
- File upstream issues (or a PR) for whichever of the three are still
  present, following the same repro write-ups above.
