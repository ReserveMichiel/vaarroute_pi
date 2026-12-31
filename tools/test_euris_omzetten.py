#!/usr/bin/env python3
"""Test van de netwerkopbouw in euris_omzetten.py, zonder internet."""
import importlib.util
import os
import sys

spec = importlib.util.spec_from_file_location(
    "omz", os.path.join(os.path.dirname(os.path.abspath(__file__)), "euris_omzetten.py"))
omz = importlib.util.module_from_spec(spec)
spec.loader.exec_module(omz)

fouten = 0


def controleer(goed, wat):
    global fouten
    print(("goed  " if goed else "FOUT  ") + wat)
    if not goed:
        fouten += 1


def vaarweg(naam, *punten, cemt="I"):
    return {"attributes": {"WW_NAME": naam, "CEMT": cemt, "ACTIVE": 1},
            "geometry": {"paths": [[list(p) for p in punten]]}}


# A en B raken elkaar (eindpunten 5 m uit elkaar); C eindigt 100 m naast het
# midden van A (T-splitsing zonder knooppunt); D ligt 2 km verderop (los).
A = vaarweg("A", (5.000, 50.000), (5.020, 50.000), (5.040, 50.000))
B = vaarweg("B", (5.04007, 50.000), (5.060, 50.010))
C = vaarweg("C", (5.020, 50.0009), (5.020, 50.020))
D = vaarweg("D", (5.000, 50.030), (5.010, 50.040))
knopen, vakken, aans = omz.bouw_netwerk([A, B, C, D])

graad = {}
for v in vakken:
    graad[v["a"]] = graad.get(v["a"], 0) + 1
    graad[v["b"]] = graad.get(v["b"], 0) + 1
namen = [v["attr"].get("WW_NAME") for v in vakken]
controleer(namen.count("A") == 2, "A is bij de aansluiting van C in tweeën geknipt (%d stukken)" % namen.count("A"))
controleer(aans == 1, "één aansluiting (C op A), D blijft los (%d)" % aans)
controleer(any(g == 3 for g in graad.values()), "er is een knooppunt met drie vaarwegen (T-splitsing)")
ab = [v for v in vakken if v["attr"].get("WW_NAME") in ("A", "B")]
gedeeld = set()
for v in ab:
    gedeeld |= {v["a"], v["b"]}
controleer(len(gedeeld) == 4, "A en B delen hun eindpunt (5 m) als één knooppunt")
controleer(omz.schone_naam("40 - MEUSE") == "Meuse", "Waalse naam '40 - MEUSE' wordt 'Meuse'")
controleer(omz.schone_naam("30 - CANAL CHARLEROI-BRUXELLES") == "Canal Charleroi-Bruxelles",
           "naam met streepje netjes")

print("\nalles goed" if not fouten else f"\n{fouten} FOUT(EN)")
sys.exit(1 if fouten else 0)
