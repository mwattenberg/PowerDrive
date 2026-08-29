# Konnect issue: `replace_component` doesn't resolve custom libraries either

**Status:** local note, not yet filed upstream. Related to the already-filed
[issue #105](https://github.com/mixelpixx/Konnect/issues/105), which covered
`add_schematic_component` / `ensure_lib_symbol` / `symbol_unit_count`.

## Summary

`replace_component` fails to resolve a symbol from our project's custom
`PowerDrive` library, even though `add_schematic_component` resolves the exact
same `lib_id` successfully. This is the same class of bug as #105 (a
resolution path that never consults `sym-lib-table`), just in a different
handler that wasn't touched by the fix built for #105.

## Repro

1. Have a component already placed from a custom registered library, e.g.
   `U202` with `lib_id = PowerDrive:NCP1117-3.3_SOT223` (or any other
   `PowerDrive:*` part).
2. Create a new symbol in the same custom library, e.g.
   `PowerDrive:TLS202B1MBV33` — confirmed resolvable, since
   `add_schematic_component(lib_id="PowerDrive:TLS202B1MBV33", ...)` places it
   without error.
3. Call:
   ```
   replace_component(schematic=..., reference="U202", new_lib_id="PowerDrive:TLS202B1MBV33")
   ```
4. Fails with:
   ```
   Library 'PowerDrive' not found in the installed KiCAD symbol libraries (lib_id 'PowerDrive:TLS202B1MBV33').
   Check the library name, the KiCAD install, or KICAD10_SYMBOL_DIR.
   ```
   — the identical error message as the original #105 bug, for a `lib_id` that
   is otherwise known-good.

## Root cause (inferred, not yet traced in source)

Almost certainly `replace_component`'s handler calls the same
non-project-aware resolver (`resolve_lib_symbol` / `ensure_lib_symbol` without
a `project_dir`) that `add_schematic_component` used to call before the #105
fix — i.e. the fix applied to
`crates/konnect-core/src/tools/sch_components.rs::handle_add_schematic_component`
and `crates/konnect-schematic-editor/src/library.rs::ensure_lib_symbol` was
local to that one call path and never propagated to whatever
`replace_component`'s handler does internally. Given the #105 fix pattern
(`resolve_lib_symbol_in(lib_id, project_dir)` variants), the likely missing
piece is that `replace_component`'s handler doesn't derive `project_dir` from
`schematic.filepath().parent()` and pass it through to the `_in` resolver
before falling back to `find_symbol_dirs()`.

## Workaround used this session

`replace_component` can't be used for any part in a custom library. Instead:
1. `delete_schematic_component(reference=X)`
2. `add_schematic_component(lib_id=<new custom lib_id>, reference=X, x=..., y=...)`
   at the same position (re-embeds the correct symbol).
3. Manually re-set `Footprint`/`Datasheet` via `edit_schematic_component`.
4. Manually re-wire: the new symbol's pins are very likely at different
   offsets than the old one (different pin count/layout), so old wire stubs
   need to be deleted (`delete_schematic_wire` by `uuid` — not by matching
   endpoint coordinates in a batch call, see note below) and re-added via
   `connect_to_net` at the new pin coordinates.

## Secondary, smaller bug noticed while working around this

`batch_delete_schematic_wire` silently deleted nothing (`{"deleted": 0,
"errors": []}`) when given entries as `{"uuid": "..."}` only, for wires that
individually deleted fine via single `delete_schematic_wire(uuid=...)` calls
right afterward. Not investigated further — possibly the batch tool expects
all four x1/y1/x2/y2 fields even when a uuid is supplied, or has a UUID-only
matching bug. Worth a look if `batch_delete_schematic_wire` gets used more.

## Suggested fix

Same shape as #105: give `replace_component`'s handler the schematic's
`project_dir` and route it through the `_in` resolver family, falling back to
`find_symbol_dirs()` only when there's no lib-table hit.

## Related: `add_schematic_component` fails too, but only for library nicknames containing spaces/parentheses

### Repro

With a project's `sym-lib-table` containing:
```
(lib (name "KiCad_WR-TBL (rev26b)") (uri "${KIPRJMOD}/Library/KiCad_WR-TBL (rev26b)/symbols/Connector_Wurth_WR-TBL.kicad_sym") ...)
```
(a nickname carrying a space and parentheses — this is the literal directory
name the Würth KiCad library ships under), `add_schematic_component` fails:
```
add_schematic_component(lib_id="KiCad_WR-TBL (rev26b):691701740004B", ...)
→ Library 'KiCad_WR-TBL (rev26b)' not found in the installed KiCAD symbol
  libraries (lib_id 'KiCad_WR-TBL (rev26b):691701740004B'). Check the library
  name, the KiCAD install, or KICAD10_SYMBOL_DIR.
```
even though `search_symbols` and `list_symbol_libraries` (given the same
`project_dir`/`project`) both correctly find and resolve the exact same
nickname/lib_id. `PowerDrive:*` (the project's own default-named library) and
core libraries (`Device:*`) place fine via `add_schematic_component` in the
same session — so this isn't the general #105 class of bug (unaware of
project_dir), it's specific to nicknames containing spaces/parens. Re-tested
with a second same-shaped library (`KiCad_WE-HCC (rev26b)`) — same failure.

Confirmed the fix: `register_symbol_library(library_path=<same file>,
nickname="WR_TBL", project=..., scope="project")` — a plain alphanumeric/underscore
nickname pointing at the identical `.kicad_sym` file — resolves immediately
via `add_schematic_component` with no other change. So the resolver
`add_schematic_component`/`replace_component` use apparently does a naive
split or lookup on the `lib_id` string that breaks on spaces and/or
parentheses in the nickname portion, unlike `search_symbols`/
`list_symbol_libraries`'s resolver.

### Workaround used this session

Renamed the offending nicknames in `sym-lib-table` from `KiCad_WR-TBL
(rev26b)` / `KiCad_WE-HCC (rev26b)` to plain `WR_TBL` / `WE_HCC` (same
`.kicad_sym` file, `${KIPRJMOD}`-relative `uri` unchanged) instead of keeping
a duplicate alias entry. No schematic content pointed at the old nicknames
except one orphaned/unused `lib_symbols` cache entry (harmless, KiCad prunes
these on its own next native save).

### Suggested fix

Whatever resolver `add_schematic_component`/`replace_component` share should
either quote/escape the nickname when parsing `lib_id`, or split on the
*last* unquoted `:` rather than naively tokenizing on all whitespace/special
characters — matching however `search_symbols`/`list_symbol_libraries`
already handle it correctly.
