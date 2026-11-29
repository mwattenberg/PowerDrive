#!/usr/bin/env python3
"""Generate the JLCPCB assembly files and the hand-assembly BOM.

Inputs (read with kicad-cli, so close nothing - only saved files are used):
  * schematic fields: Value, Footprint, LCSC, MPN, Manufacturer, Sourcing
    (Sourcing is set by set_sourcing.py: "JLCPCB" or "Self")
  * PCB placement: side and position of every footprint

Outputs:
  Output/JLCPCB/BOM-PowerDrive.csv        JLCPCB BOM  (top side, Sourcing=JLCPCB)
  Output/JLCPCB/CPL-PowerDrive.csv        JLCPCB pick-and-place for the same parts
  Output/BOM/PowerDrive-BOM-hand-assembly.csv  everything else, with the reason
  Output/BOM/PowerDrive-BOM-full.csv      all parts, with Sourcing and Side

Usage:  python Design/Scripts/make_jlc_outputs.py
Exits non-zero if a JLCPCB part has no LCSC number or schematic and PCB disagree.
"""
import csv
import re
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KICAD_CLI = "kicad-cli"
for cand in (Path("D:/Programs/KiCad/bin/kicad-cli.exe"),
             Path("C:/Program Files/KiCad/10.0/bin/kicad-cli.exe")):
    if cand.exists():
        KICAD_CLI = str(cand)
        break


def natkey(ref):
    m = re.match(r"([A-Za-z#]+)(\d+)", ref)
    return (m.group(1), int(m.group(2))) if m else (ref, 0)


def run(args):
    r = subprocess.run([KICAD_CLI] + args, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"kicad-cli failed: {' '.join(args)}\n{r.stdout}\n{r.stderr}")


def read_inputs(tmp):
    bom_csv, pos_csv = tmp / "bom.csv", tmp / "pos.csv"
    run(["sch", "export", "bom", "--group-by", "", "--exclude-dnp",
         "--fields", "Reference,Value,Footprint,LCSC,MPN,Manufacturer,Sourcing",
         "-o", str(bom_csv), str(ROOT / "PowerDrive.kicad_sch")])
    run(["pcb", "export", "pos", "--format", "csv", "--units", "mm", "--side", "both",
         "-o", str(pos_csv), str(ROOT / "PowerDrive.kicad_pcb")])
    parts = {r["Reference"]: r for r in csv.DictReader(open(bom_csv, encoding="utf-8"))}
    pos = {r["Ref"]: r for r in csv.DictReader(open(pos_csv, encoding="utf-8"))}
    return parts, pos


def group(rows, key):
    g = defaultdict(list)
    for r in rows:
        g[key(r)].append(r)
    return sorted(g.items(), key=lambda kv: natkey(kv[1][0]["Reference"]))


def write(path, header, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(header)
        w.writerows(rows)


def main():
    with tempfile.TemporaryDirectory() as t:
        parts, pos = read_inputs(Path(t))

    errors = []
    for ref, p in parts.items():
        if ref not in pos:
            errors.append(f"{ref}: in schematic but not on PCB")
        p["Side"] = pos.get(ref, {}).get("Side", "?")
        if p["Sourcing"] not in ("JLCPCB", "Self"):
            errors.append(f"{ref}: Sourcing field is '{p['Sourcing']}' (run set_sourcing.py)")
        if p["Sourcing"] == "JLCPCB" and not p["LCSC"]:
            errors.append(f"{ref}: Sourcing=JLCPCB but no LCSC number")
    board_only = sorted(set(pos) - set(parts), key=natkey)

    jlc = [p for p in parts.values() if p["Sourcing"] == "JLCPCB" and p["Side"] == "top"]
    hand = [p for p in parts.values() if p not in jlc]
    for p in hand:
        p["Note"] = ("self-sourced" if p["Sourcing"] == "Self"
                     else "jelly bean on bottom side - order loose via LCSC")

    # --- JLCPCB BOM + CPL -----------------------------------------------
    bom_rows = []
    for (val, fp, lcsc), rows in group(jlc, lambda r: (r["Value"], r["Footprint"], r["LCSC"])):
        refs = sorted((r["Reference"] for r in rows), key=natkey)
        bom_rows.append([val, ",".join(refs), fp, lcsc])
    write(ROOT / "Output/JLCPCB/BOM-PowerDrive.csv",
          ["Comment", "Designator", "Footprint", "LCSC Part #"], bom_rows)

    cpl_rows = []
    for p in sorted(jlc, key=lambda r: natkey(r["Reference"])):
        q = pos[p["Reference"]]
        cpl_rows.append([p["Reference"], f"{float(q['PosX']):.6f}mm", f"{float(q['PosY']):.6f}mm",
                         "Top", f"{float(q['Rot']):.6f}"])
    write(ROOT / "Output/JLCPCB/CPL-PowerDrive.csv",
          ["Designator", "Mid X", "Mid Y", "Layer", "Rotation"], cpl_rows)

    # --- hand-assembly and full BOM ---------------------------------------
    def bom_table(rows, extra):
        out = []
        key = lambda r: (r["Value"], r["Footprint"], r["LCSC"], r["MPN"], r["Manufacturer"],
                         r["Sourcing"], r["Side"]) + tuple(r[e] for e in extra)
        for k, rs in group(rows, key):
            refs = sorted((r["Reference"] for r in rs), key=natkey)
            out.append([k[0], ",".join(refs), k[1], len(refs), k[2], k[3], k[4], k[5], k[6]]
                       + list(k[7:]))
        return out

    head = ["Value", "Designators", "Footprint", "Qty", "LCSC", "MPN", "Manufacturer",
            "Sourcing", "Side"]
    hand_rows = bom_table(hand, ["Note"])
    hand_rows.sort(key=lambda r: (r[7] != "Self", natkey(r[1].split(",")[0])))
    write(ROOT / "Output/BOM/PowerDrive-BOM-hand-assembly.csv", head + ["Note"], hand_rows)
    write(ROOT / "Output/BOM/PowerDrive-BOM-full.csv", head, bom_table(list(parts.values()), []))

    # --- report -----------------------------------------------------------
    n_hand_self = sum(1 for p in hand if p["Sourcing"] == "Self")
    print(f"JLCPCB (top):        {len(jlc)} placements, {len(bom_rows)} BOM lines")
    print(f"hand, self-sourced:  {n_hand_self}")
    bottom = sorted((p["Reference"] for p in hand if p["Sourcing"] == "JLCPCB"), key=natkey)
    print(f"hand, bottom jelly beans ({len(bottom)}): {', '.join(bottom)}")
    if board_only:
        print("board-only footprints (not in BOM):", ", ".join(board_only))
    if errors:
        print("\nERRORS:\n  " + "\n  ".join(errors))
        sys.exit(1)


main()
