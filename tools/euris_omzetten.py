#!/usr/bin/env python3
"""EuRIS-gegevens (België, Duitsland, Frankrijk, Luxemburg) omzetten naar
dezelfde lagen als de vaarweggegevens van Rijkswaterstaat, zodat de plugin
ze op dezelfde manier kan inlezen.

Bron: EuRIS (eurisportal.eu), open API's, zonder token.
"API/Service Fairways, RIS Index en Bridges incorporated from EuRIS (eurisportal.eu)".

Gebruik:
    python3 tools/euris_omzetten.py UITMAP           # ophalen + omzetten
    python3 tools/euris_omzetten.py UITMAP --cache C  # ruwe antwoorden bewaren/hergebruiken

Uit: UITMAP/{vaarwegvak,vaarwegjunctie,brug,opening,sluis,sluiskolk,isrs,vaarweg,max_afmeting}.0.json
en UITMAP/bron.txt.

De vaarwegen in EuRIS zijn losse lijnen. Het script maakt er een netwerk van:
eindpunten binnen 15 m worden één knooppunt; een los eind dat binnen 300 m van
een andere vaarweg ligt, wordt daar aangesloten (die vaarweg wordt dan op dat
punt gesplitst). De aansluiting op het Nederlandse net gebeurt in de plugin.
"""
import json
import math
import re
import os
import sys
import time
import urllib.parse
import urllib.request
from collections import defaultdict

BASIS = "https://www.eurisportal.eu"
LANDEN = ["BE", "DE", "FR", "LU"]
ID0 = 1_500_000_000  # ids ver boven die van Rijkswaterstaat (past nog in 32 bits)
SNAP_KM = 0.015
AANSLUIT_KM = 0.30
OBJECT_KM = 0.15

CACHE = None


def haal(url, pogingen=4):
    """GET met nette pauze en herhaling; antwoorden optioneel uit/naar de cache."""
    if CACHE:
        naam = os.path.join(CACHE, urllib.parse.quote(url, safe="")[:200] + ".json")
        if os.path.exists(naam):
            with open(naam, encoding="utf-8") as f:
                return json.load(f)
    for i in range(pogingen):
        try:
            req = urllib.request.Request(url, headers={"Accept": "application/json",
                                                       "User-Agent": "vaarroute_pi (OpenCPN plugin)"})
            with urllib.request.urlopen(req, timeout=180) as r:
                data = json.loads(r.read().decode("utf-8"))
            break
        except Exception as e:  # noqa: BLE001
            if i == pogingen - 1:
                raise
            print("  opnieuw:", e, file=sys.stderr)
            time.sleep(5 * (i + 1))
    time.sleep(0.4)  # EuRIS niet belasten
    if CACHE:
        with open(naam, "w", encoding="utf-8") as f:
            json.dump(data, f)
    return data


def vaarwegen(land):
    q = urllib.parse.urlencode({
        "where": f"CNTRYCODE='{land}'", "returnGeometry": "true", "outSR": "4326", "f": "json",
        "outFields": "OBJECTID,CODE,NAME,CEMT,WW_NAME,RT_NAME,MLENCON,MWIDCON,MDRAUGHTCM,ACTIVE,WWAUTHORIT"})
    d = haal(f"{BASIS}/api/arcgis/rest/services/fairways/0/query?{q}")
    if d.get("exceededTransferLimit"):
        raise RuntimeError(f"te veel vaarwegen voor {land}: paginering nodig")
    return d["features"]


def ris_index(filter_):
    """Alle RIS-index-objecten voor een OData-filter (100 per pagina)."""
    uit, skip = [], 0
    while True:
        # vaste volgorde, anders schuiven pagina's en missen we objecten
        q = urllib.parse.urlencode({"$filter": filter_, "$orderby": "isrs", "$skip": skip, "$count": "true"},
                                   safe="$'(),")
        d = haal(f"{BASIS}/visuris/api/RisIndices_v2/GetRISIndexObjectsAllFields?{q}")
        items = d.get("items") or []
        gezien = {x["isrs"] for x in uit}
        uit += [x for x in items if x["isrs"] not in gezien]
        skip += len(items)
        if not items or skip >= (d.get("count") or 0):
            return uit


# ---------------------------------------------------------------- meetkunde

def km(a, b):
    kx = 111.32 * math.cos(math.radians((a[1] + b[1]) / 2))
    return math.hypot((a[0] - b[0]) * kx, (a[1] - b[1]) * 110.57)


def op_stuk(p, a, b):
    """(afstand km, t, punt) van p tot stuk a-b."""
    kx = 111.32 * math.cos(math.radians(p[1]))
    ax, ay = (a[0] - p[0]) * kx, (a[1] - p[1]) * 110.57
    bx, by = (b[0] - p[0]) * kx, (b[1] - p[1]) * 110.57
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    t = 0.0 if l2 == 0 else max(0.0, min(1.0, -(ax * dx + ay * dy) / l2))
    return math.hypot(ax + t * dx, ay + t * dy), t, (a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]))


def lengte(lijn):
    return sum(km(lijn[i], lijn[i + 1]) for i in range(len(lijn) - 1))


class Raster:
    """Eenvoudige ruimtelijke index op stukken van lijnen (cel ~ 1 km)."""

    def __init__(self):
        self.cellen = defaultdict(list)

    @staticmethod
    def cel(p):
        return int(p[0] * 70), int(p[1] * 110)

    def voeg(self, sleutel, a, b):
        c1, c2 = self.cel(a), self.cel(b)
        for x in range(min(c1[0], c2[0]), max(c1[0], c2[0]) + 1):
            for y in range(min(c1[1], c2[1]), max(c1[1], c2[1]) + 1):
                self.cellen[(x, y)].append(sleutel)

    def rond(self, p):
        cx, cy = self.cel(p)
        gezien = set()
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for s in self.cellen.get((cx + dx, cy + dy), ()):
                    if s not in gezien:
                        gezien.add(s)
                        yield s


# ---------------------------------------------------------------- netwerk

def bouw_netwerk(features):
    lijnen = []  # [dict(attr, punten)]
    for f in features:
        a = f["attributes"]
        if a.get("ACTIVE") == 0:
            continue
        for pad in (f.get("geometry") or {}).get("paths", []):
            pts = [(round(x, 6), round(y, 6)) for x, y in pad]
            schoon = [pts[0]]
            for p in pts[1:]:
                if p != schoon[-1]:
                    schoon.append(p)
            if len(schoon) >= 2:
                lijnen.append({"attr": a, "pts": schoon})

    # 1. losse einden aansluiten op een andere vaarweg (splitsen)
    def eindsleutel(p):
        return round(p[0] / 0.0002), round(p[1] / 0.00013)

    def tel_einden():
        t = defaultdict(int)
        for ln in lijnen:
            for p in (ln["pts"][0], ln["pts"][-1]):
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        pass
                t[eindsleutel(p)] += 1
        return t

    einden = tel_einden()
    raster = Raster()
    for i, ln in enumerate(lijnen):
        for j in range(len(ln["pts"]) - 1):
            raster.voeg((i, j), ln["pts"][j], ln["pts"][j + 1])

    alle_einden = [p for ln in lijnen for p in (ln["pts"][0], ln["pts"][-1])]
    eind_raster = defaultdict(list)
    for p in alle_einden:
        eind_raster[Raster.cel(p)].append(p)

    def heeft_buur_eind(p, eigen):
        cx, cy = Raster.cel(p)
        n = 0
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for q in eind_raster.get((cx + dx, cy + dy), ()):
                    if km(p, q) <= SNAP_KM:
                        n += 1
        return n > 1  # zichzelf telt één keer

    splits = defaultdict(list)  # lijn-index -> [(j, t, punt)]
    aansluitingen = []  # (los punt, punt op lijn)
    for i, ln in enumerate(lijnen):
        for p in (ln["pts"][0], ln["pts"][-1]):
            if heeft_buur_eind(p, i):
                continue
            beste = (AANSLUIT_KM, None)
            for (k, j) in raster.rond(p):
                if k == i:
                    continue
                d, t, q = op_stuk(p, lijnen[k]["pts"][j], lijnen[k]["pts"][j + 1])
                if d < beste[0]:
                    beste = (d, (k, j, t, q))
            if beste[1]:
                k, j, t, q = beste[1]
                splits[k].append((j, t, q))
                aansluitingen.append((p, q))

    nieuwe = []
    for i, ln in enumerate(lijnen):
        pts = ln["pts"]
        if i not in splits:
            nieuwe.append(ln)
            continue
        # punten invoegen en op die punten knippen
        invoeg = sorted(splits[i], key=lambda s: (s[0], s[1]))
        stukken, huidig = [], [pts[0]]
        jj = 0
        for j in range(len(pts) - 1):
            while jj < len(invoeg) and invoeg[jj][0] == j:
                q = (round(invoeg[jj][2][0], 6), round(invoeg[jj][2][1], 6))
                if q != huidig[-1]:
                    huidig.append(q)
                if len(huidig) >= 2:
                    stukken.append(huidig)
                huidig = [q]
                jj += 1
            if pts[j + 1] != huidig[-1]:
                huidig.append(pts[j + 1])
        if len(huidig) >= 2:
            stukken.append(huidig)
        for s in stukken:
            if lengte(s) > 0.001:
                nieuwe.append({"attr": ln["attr"], "pts": s})
    for p, q in aansluitingen:
        if km(p, q) > SNAP_KM:
            nieuwe.append({"attr": {"CODE": "aansluiting", "WW_NAME": None, "CEMT": None},
                           "pts": [p, (round(q[0], 6), round(q[1], 6))]})
    lijnen = nieuwe

    # 2. knooppunten: eindpunten binnen SNAP_KM samenvoegen
    knopen = []  # punten
    knoop_raster = defaultdict(list)

    def knoop(p):
        cx, cy = Raster.cel(p)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for n in knoop_raster.get((cx + dx, cy + dy), ()):
                    if km(p, knopen[n]) <= SNAP_KM:
                        return n
        knopen.append(p)
        knoop_raster[(cx, cy)].append(len(knopen) - 1)
        return len(knopen) - 1

    vakken = []
    for ln in lijnen:
        a, b = knoop(ln["pts"][0]), knoop(ln["pts"][-1])
        if a == b and lengte(ln["pts"]) < 0.05:
            continue
        vakken.append({"attr": ln["attr"], "pts": ln["pts"], "a": a, "b": b})
    return knopen, vakken, len(aansluitingen)


# ---------------------------------------------------------------- objecten

TYPES = {"Fixed bridge": "VST", "Bascule bridge": "BC", "Lift bridge": "HEF", "Swing Bridge": "DR",
         "Drawbridge": "OPH", "Swing bridge": "DR", "Pontoon bridge": "PON", "Retractable bridge": "SCH"}


def koppel(vakken):
    raster = Raster()
    for i, v in enumerate(vakken):
        for j in range(len(v["pts"]) - 1):
            raster.voeg((i, j), v["pts"][j], v["pts"][j + 1])

    def dichtstbij(p):
        beste = (OBJECT_KM, None)
        for (i, j) in raster.rond(p):
            d, _, _ = op_stuk(p, vakken[i]["pts"][j], vakken[i]["pts"][j + 1])
            if d < beste[0]:
                beste = (d, i)
        return beste[1]
    return dichtstbij


def schone_naam(n):
    """'40 - MEUSE' -> 'Meuse' (Waalse vaarwegnummers en hoofdletters weg)."""
    if not n:
        return n
    n = re.sub(r"^\d+\s*-\s*", "", n.strip())
    if n.isupper():
        n = " ".join("-".join(d.capitalize() for d in w.split("-")) if len(w) > 2 else w.lower()
                     for w in n.split())
        n = n[0].upper() + n[1:]
    return n


def feature(props, geom=None):
    f = {"type": "Feature", "properties": props}
    if geom:
        f["geometry"] = geom
    return f


def schrijf(uit, laag, features):
    with open(os.path.join(uit, f"{laag}.0.json"), "w", encoding="utf-8") as f:
        json.dump({"type": "FeatureCollection", "features": features}, f, ensure_ascii=False,
                  separators=(",", ":"))


def main():
    global CACHE
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    uit = sys.argv[1]
    if "--cache" in sys.argv:
        CACHE = sys.argv[sys.argv.index("--cache") + 1]
        os.makedirs(CACHE, exist_ok=True)
    os.makedirs(uit, exist_ok=True)

    print("vaarwegen ophalen…")
    fw = []
    for land in LANDEN:
        f = vaarwegen(land)
        print(f"  {land}: {len(f)}")
        fw += f
    knopen, vakken, n_aans = bouw_netwerk(fw)
    print(f"netwerk: {len(knopen)} knooppunten, {len(vakken)} vakken, {n_aans} aansluitingen")

    print("bruggen en sluiskolken ophalen…")
    bruggen, kolken = [], []
    for land in ["BE", "DE", "FR", "LU"]:
        b = ris_index(f"countryCode eq '{land}' and startswith(function,'bridge')")
        k = ris_index(f"countryCode eq '{land}' and function eq 'lokbsn'")
        print(f"  {land}: {len(b)} brugopeningen, {len(k)} sluiskolken")
        bruggen += b
        kolken += k
    openingen = {o["locode"]: o for o in haal(f"{BASIS}/visuris/api/BridgeAreas/GetBridgeOpenings")}

    dichtstbij = koppel(vakken)
    isrs_ids, isrs_out = {}, []

    def isrs_id(code):
        if code not in isrs_ids:
            isrs_ids[code] = ID0 + 800_000_000 + len(isrs_ids)
            isrs_out.append(feature({"id": isrs_ids[code], "code": code}))
        return isrs_ids[code]

    # vakken en knopen
    vak_f, knoop_f, maxdim_f, vaarweg_f = [], [], [], []
    for n, p in enumerate(knopen):
        knoop_f.append(feature({"id": ID0 + n}, {"type": "Point", "coordinates": list(p)}))
    namen = {}
    for i, v in enumerate(vakken):
        a = v["attr"]
        vid = ID0 + 100_000_000 + i
        naam = schone_naam(a.get("WW_NAME") or a.get("RT_NAME") or "")
        fw_id = namen.setdefault(naam, ID0 + 200_000_000 + len(namen))
        lang = lengte(v["pts"])
        vak_f.append(feature({
            "id": vid, "fairwayid": fw_id, "startjunctionid": ID0 + v["a"], "endjunctionid": ID0 + v["b"],
            "routeid": vid, "routekmbegin": 0, "routekmend": round(lang, 3),
            "name": a.get("NAME"), "cemt": a.get("CEMT"), "bron": "EuRIS"},
            {"type": "LineString", "coordinates": [list(p) for p in v["pts"]]}))
        # onwaarschijnlijke waarden (bijv. 1 m breed) als onbekend behandelen
        lengte_m = (a.get("MLENCON") or 0) / 100
        breedte_m = (a.get("MWIDCON") or 0) / 100
        diepte_m = (a.get("MDRAUGHTCM") or 0) / 100
        lengte_m = lengte_m if lengte_m >= 15 else None
        breedte_m = breedte_m if breedte_m >= 3 else None
        diepte_m = diepte_m if diepte_m >= 0.8 else None
        if lengte_m or breedte_m or diepte_m:
            maxdim_f.append(feature({
                "routeid": vid, "routekmbegin": 0, "routekmend": round(lang, 3),
                "generallength": lengte_m, "generalwidth": breedte_m,
                "generalheight": None, "generaldepth": diepte_m}))
    for naam, fid in namen.items():
        vaarweg_f.append(feature({"id": fid, "name": naam}))

    # bruggen: openingen gegroepeerd per brug (relatedISRS)
    brug_f, opening_f, brug_ids = [], [], {}
    zonder_vak = 0
    for o in bruggen:
        p = (o.get("lon"), o.get("lat"))
        if p[0] is None or p[1] is None:
            continue
        vi = dichtstbij(p)
        if vi is None:
            zonder_vak += 1
            continue
        vid = ID0 + 100_000_000 + vi
        ouder = o.get("relatedISRS") or o["isrs"]
        if ouder not in brug_ids:
            brug_ids[ouder] = ID0 + 300_000_000 + len(brug_ids)
            brug_f.append(feature({
                "id": brug_ids[ouder], "name": o.get("objectName"), "fairwaysectionid": vid,
                "isrsid": isrs_id(ouder), "city": o.get("locationName")},
                {"type": "Point", "coordinates": [p[0], p[1]]}))
        e = openingen.get(o["isrs"], {})
        # 0 betekent in EuRIS meestal 'niet ingevuld'
        def maat(*waarden):
            for w in waarden:
                if w is not None and w > 0:
                    return w
            return None
        h = maat(o.get("clearanceHeightValue"), (e.get("cl_heightc") or 0) / 100)
        w = maat(o.get("clearanceWidth"), (e.get("cl_width") or 0) / 100)
        soort = e.get("type") or o.get("functionMessage") or ""
        opening_f.append(feature({
            "id": ID0 + 400_000_000 + len(opening_f), "parentid": brug_ids[ouder], "fairwaysectionid": vid,
            "isrsid": isrs_id(o["isrs"]), "name": o.get("objectName"),
            "type": TYPES.get(soort, "BEW" if e.get("operable") else "VST"),
            "parentgeotype": "bridge", "clearanceheightclosed": h, "width": w,
            "note": e.get("remark")},
            {"type": "Point", "coordinates": [p[0], p[1]]}))

    # sluizen: kolken gegroepeerd per sluis (relatedISRS)
    sluis_f, kolk_f, sluis_ids = [], [], {}
    for k in kolken:
        p = (k.get("lon"), k.get("lat"))
        if p[0] is None:
            continue
        vi = dichtstbij(p)
        if vi is None:
            zonder_vak += 1
            continue
        vid = ID0 + 100_000_000 + vi
        ouder = k.get("relatedISRS") or k["isrs"]
        if ouder not in sluis_ids:
            sluis_ids[ouder] = ID0 + 500_000_000 + len(sluis_ids)
            naam = (k.get("objectName") or "").replace("Sluiskolk van ", "Sluis ")
            sluis_f.append(feature({
                "id": sluis_ids[ouder], "name": naam, "fairwaysectionid": vid,
                "isrsid": isrs_id(ouder), "city": k.get("locationName")},
                {"type": "Point", "coordinates": [p[0], p[1]]}))
        kolk_f.append(feature({
            "id": ID0 + 600_000_000 + len(kolk_f), "parentid": sluis_ids[ouder], "fairwaysectionid": vid,
            "isrsid": isrs_id(k["isrs"]), "name": k.get("objectName"),
            "length": (k.get("availableLength") or k.get("vesselConvoyLength") or None),
            "width": (k.get("clearanceWidth") or k.get("vesselConvoyBreadth") or None),
            "gatewidth": k.get("clearanceWidth") or None}))

    # vaarwegbeheerders zonder één brug of sluis in EuRIS (bijv. Wallonië, SPW):
    # daar weten we niets van de kunstwerken; de plugin meldt dat langs de route
    vak_beheer = {ID0 + 100_000_000 + i: (v["attr"].get("WWAUTHORIT") or "").strip()
                  for i, v in enumerate(vakken)}
    per_beheer = defaultdict(int)
    for f in brug_f + sluis_f:
        per_beheer[vak_beheer.get(f["properties"]["fairwaysectionid"], "")] += 1
    leeg = {b for b in set(vak_beheer.values()) if b and per_beheer[b] == 0}
    n_leeg = 0
    for f in vak_f:
        if vak_beheer.get(f["properties"]["id"]) in leeg:
            f["properties"]["zonder_objecten"] = True
            n_leeg += 1
    print(f"beheerders zonder kunstwerken: {sorted(leeg)} ({n_leeg} vakken)")

    for laag, f in [("vaarwegjunctie", knoop_f), ("vaarwegvak", vak_f), ("brug", brug_f),
                    ("opening", opening_f), ("sluis", sluis_f), ("sluiskolk", kolk_f),
                    ("isrs", isrs_out), ("vaarweg", vaarweg_f), ("max_afmeting", maxdim_f)]:
        schrijf(uit, laag, f)
    with open(os.path.join(uit, "bron.txt"), "w", encoding="utf-8") as f:
        f.write(time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()) + "\n")
        f.write("API/Service Fairways, RIS Index en Bridges incorporated from EuRIS (eurisportal.eu)\n")
    # niet publiceren als het er verdacht weinig zijn (EuRIS gaf een half antwoord)
    if len(vak_f) < 2000 or len(opening_f) < 5000 or len(kolk_f) < 1500:
        print("FOUT: te weinig gegevens, niet gebruiken", file=sys.stderr)
        sys.exit(2)
    print(f"klaar: {len(vak_f)} vakken, {len(brug_f)} bruggen ({len(opening_f)} openingen), "
          f"{len(sluis_f)} sluizen ({len(kolk_f)} kolken); {zonder_vak} objecten niet bij een vaarweg")


if __name__ == "__main__":
    main()
