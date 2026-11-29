#!/usr/bin/env python3
"""Mark the parts that are assembled by hand (not by JLCPCB) as Do-Not-Populate.

Edits the KiCad 10 S-expression files in place:
  * schematic symbols : (dnp no)  -> (dnp yes)
  * PCB footprints    : (attr smd) -> (attr smd dnp)   (same for through_hole)

Usage:  python Design/Scripts/set_dnp.py [--apply]
Without --apply it only reports what would change.  Close KiCad first when
using --apply, otherwise KiCad will overwrite the result on its next save.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# --- hand-assembled references ------------------------------------------
HAND = {
    # connectors
    "J1", "J2", "J3", "J4", "J5", "J6", "J7",
    # electrolytic capacitors
    "C3", "C4",
    # Infineon: eFuse, MCU, CAN PHY, hall sensors, gate drivers, MOSFETs
    "U1", "U5", "U6", "U7",
    "U8", "U10", "U12", "U14",
    "U9", "U11", "U13", "U15",
    "Q1", "Q2", "Q3", "Q4", "Q5", "Q6", "Q7", "Q8",
    # TDK
    "U2", "U17",
    # Wurth
    "FB1", "L1",
    # Coilcraft
    "L3", "L4", "L5", "L6",
}

APPLY = "--apply" in sys.argv
CLEAR = "--clear" in sys.argv  # undo: hand-assemble everything


def split_blocks(text, opener):
    """Yield (start, end) of top-level blocks starting with `opener` at 1-tab indent."""
    pos = 0
    while True:
        start = text.find("\n\t" + opener, pos)
        if start < 0:
            return
        start += 1
        depth, i = 0, start
        in_str = False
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


def process_sch(path):
    text = path.read_text(encoding="utf-8")
    out, last, changed = [], 0, []
    for s, e in split_blocks(text, "(symbol\n"):
        blk = text[s:e]
        if "(lib_id" not in blk[:200]:
            continue
        # Only references of the real project count; sub-sheets carry stale
        # (project "phase_leg") etc. instance entries from earlier standalone use.
        refs = []
        for part in blk.split('(project "')[1:]:
            if part.startswith('PowerDrive"'):
                refs += re.findall(r'\(reference "([^"]+)"\)', part)
        if not refs:
            refs = re.findall(r'\(property "Reference" "([^"]+)"', blk)
        hits = [r for r in refs if r in HAND]
        if not hits:
            continue
        if len(hits) != len(refs):
            print(f"  !! {path.name}: mixed instances {refs}")
        new = (blk.replace("(dnp yes)", "(dnp no)", 1) if CLEAR
               else blk.replace("(dnp no)", "(dnp yes)", 1))
        if new != blk:
            out.append(text[last:s])
            out.append(new)
            last = e
            changed += hits
    out.append(text[last:])
    if changed and APPLY:
        path.write_text("".join(out), encoding="utf-8", newline="")
    return changed


def process_pcb(path):
    text = path.read_text(encoding="utf-8")
    out, last, changed, found = [], 0, [], set()
    for s, e in split_blocks(text, "(footprint "):
        blk = text[s:e]
        m = re.search(r'\(property "Reference" "([^"]+)"', blk)
        if not m or m.group(1) not in HAND:
            continue
        found.add(m.group(1))
        m_ref = m.group(1)
        new = re.sub(r"\(attr (smd|through_hole)\)", r"(attr \1 dnp)", blk, count=1)
        if new == blk and "(attr " not in blk:  # footprint without any attr line
            new = blk.replace("\t\t(duplicate_pad_numbers_are_jumpers",
                              "\t\t(attr dnp)\n\t\t(duplicate_pad_numbers_are_jumpers", 1)
        if new != blk:
            out.append(text[last:s])
            out.append(new)
            last = e
            changed.append(m.group(1))
    out.append(text[last:])
    missing = HAND - found
    if missing:
        print("  !! not on PCB:", sorted(missing))
    if changed and APPLY:
        path.write_text("".join(out), encoding="utf-8", newline="")
    return changed


def main():
    total = []
    for sch in sorted(ROOT.glob("*.kicad_sch")):
        c = process_sch(sch)
        print(f"{sch.name}: {len(c)} symbols -> DNP  {sorted(c)}")
        total += c
    if "--no-pcb" not in sys.argv:
        c = process_pcb(ROOT / "PowerDrive.kicad_pcb")
        print(f"PowerDrive.kicad_pcb: {len(c)} footprints -> DNP")
    print("applied" if APPLY else "dry run (use --apply)")
    sch_unique = set(total)
    print("schematic refs not found:", sorted(HAND - sch_unique))


main()
