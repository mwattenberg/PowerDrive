#!/usr/bin/env python3
"""Tag every schematic symbol with who supplies the part.

Adds (or updates) a hidden "Sourcing" field on each placed symbol:
  * "JLCPCB" : jelly-bean part bought and placed by JLCPCB (needs an LCSC number)
  * "Self"   : part sourced by us (Infineon, Wurth, TDK, Coilcraft, THT parts)

Which side of the board a part is on is not decided here: make_jlc_outputs.py
reads that from the PCB, and only top-side "JLCPCB" parts go to the JLCPCB
assembly BOM/CPL. Bottom-side jelly beans end up in the hand-assembly BOM with
their LCSC number, so they can be ordered as loose parts in the same order.

Also fills in Manufacturer/MPN/LCSC where listed in EXTRA below.

Usage:  python Design/Scripts/set_sourcing.py [--apply]
Without --apply it only reports what would change. Close the schematic editor
first when using --apply, otherwise KiCad overwrites the result on its next save.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APPLY = "--apply" in sys.argv

# --- parts we source ourselves --------------------------------------------
SELF = {
    # Infineon: eFuse, MCU, CAN PHY, current sensor, gate drivers, hall sensors, MOSFETs
    "U1", "U5", "U6", "U7",
    "U8", "U10", "U12", "U14",
    "U9", "U11", "U13", "U15",
    "Q1", "Q2", "Q3", "Q4", "Q5", "Q6", "Q7", "Q8",
    # TDK
    "U2", "U17",
    # Wurth: ferrite, buck inductor, USB-C receptacle, TVS array
    "FB1", "L1", "J5", "D9",
    # Coilcraft
    "L3", "L4", "L5", "L6",
    # through-hole: bulk caps, connectors, headers
    "C3", "C4", "J1", "J2", "J3", "J4", "J6",
}

# --- extra fields to fill (only where not already set) ---------------------
INFINEON = {"U1", "U5", "U6", "U7", "U8", "U10", "U12", "U14",
            "U9", "U11", "U13", "U15", "Q1", "Q2", "Q3", "Q4", "Q5", "Q6", "Q7", "Q8"}
EXTRA = {r: {"Manufacturer": "Infineon"} for r in INFINEON}
EXTRA.update({
    "FB1": {"Manufacturer": "Wurth Elektronik", "MPN": "74279221100"},
    "L1": {"Manufacturer": "Wurth Elektronik", "MPN": "744053101"},
    "J5": {"Manufacturer": "Wurth Elektronik", "MPN": "629722010114"},
    "D9": {"Manufacturer": "Wurth Elektronik", "MPN": "824014"},
    "L3": {"Manufacturer": "Coilcraft", "MPN": "XGL4030-222MEC"},
    "L4": {"Manufacturer": "Coilcraft", "MPN": "XGL4030-222MEC"},
    "L5": {"Manufacturer": "Coilcraft", "MPN": "XGL4030-222MEC"},
    "L6": {"Manufacturer": "Coilcraft", "MPN": "XGL4030-222MEC"},
    "J7": {"Manufacturer": "JST", "MPN": "BM08B-GHS-TBT(LF)(SN)", "LCSC": "C133062"},
})

PROP_TMPL = ('\t\t(property "{key}" "{val}"\n'
             '\t\t\t(at {x} {y} 0)\n'
             '\t\t\t(hide yes)\n'
             '\t\t\t(show_name no)\n'
             '\t\t\t(do_not_autoplace no)\n'
             '\t\t\t(effects\n'
             '\t\t\t\t(font\n'
             '\t\t\t\t\t(size 1.27 1.27)\n'
             '\t\t\t\t)\n'
             '\t\t\t)\n'
             '\t\t)\n')


def split_blocks(text, opener):
    """Yield (start, end) of top-level blocks starting with `opener` at 1-tab indent."""
    pos = 0
    while True:
        start = text.find("\n\t" + opener, pos)
        if start < 0:
            return
        start += 1
        depth, i, in_str = 0, start, False
        while True:
            c = text[i]
            if in_str:
                if c == "\\":
                    i += 1
                elif c == '"':
                    in_str = False
            elif c == '"':
                in_str = True
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        yield start, i + 1
        pos = i + 1


def symbol_refs(blk):
    """References this symbol carries in the PowerDrive project (all sheet instances)."""
    refs = []
    for part in blk.split('(project "')[1:]:
        if part.startswith('PowerDrive"'):
            refs += re.findall(r'\(reference "([^"]+)"\)', part)
    return refs or re.findall(r'\(property "Reference" "([^"]+)"', blk)


def set_prop(blk, key, val, overwrite):
    """Set property `key` in a symbol block; returns (new_block, changed)."""
    m = re.search(r'\(property "%s" "([^"]*)"' % re.escape(key), blk)
    if m:
        if m.group(1) == val or (m.group(1) and not overwrite):
            return blk, False
        return blk[:m.start(1)] + val + blk[m.end(1):], True
    at = re.search(r'\(at ([-\d.]+) ([-\d.]+)', blk)
    x, y = (at.group(1), at.group(2)) if at else ("0", "0")
    # insert after the last top-level property of the symbol
    last = None
    for pm in re.finditer(r"\n\t\t\(property ", blk):
        last = pm
    depth, i = 0, last.start() + 1
    while True:
        c = blk[i]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                break
        i += 1
    ins = i + 1  # right after the property's closing paren
    prop = "\n" + PROP_TMPL.format(key=key, val=val, x=x, y=y).rstrip("\n")
    return blk[:ins] + prop + blk[ins:], True


def process(path, seen):
    text = path.read_text(encoding="utf-8")
    out, last, log = [], 0, []
    for s, e in split_blocks(text, "(symbol\n"):
        blk = text[s:e]
        if "(lib_id" not in blk[:200] or '(lib_id "power:' in blk[:300]:
            continue
        refs = [r for r in symbol_refs(blk) if not r.startswith("#")]
        if not refs:
            continue
        kinds = {"Self" if r in SELF else "JLCPCB" for r in refs}
        if len(kinds) > 1:
            print(f"  !! {path.name}: instances {refs} disagree on sourcing - skipped")
            continue
        new, changed = set_prop(blk, "Sourcing", kinds.pop(), overwrite=True)
        for r in refs:
            for k, v in EXTRA.get(r, {}).items():
                new, c = set_prop(new, k, v, overwrite=False)
                changed |= c
        seen.update(refs)
        if changed:
            out.append(text[last:s])
            out.append(new)
            last = e
            log += refs
    out.append(text[last:])
    if log and APPLY:
        path.write_text("".join(out), encoding="utf-8", newline="")
    return log


def main():
    seen = set()
    for sch in sorted(ROOT.glob("*.kicad_sch")):
        log = process(sch, seen)
        print(f"{sch.name}: {len(log)} symbols updated")
    missing = (SELF | set(EXTRA)) - seen
    if missing:
        print("  !! listed but not found in schematic:", sorted(missing))
    print("applied" if APPLY else "dry run (use --apply)")


main()
