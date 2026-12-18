"""Welke FIS-gegevens de plugin ophaalt: laag-id, velden, wel/geen geometrie.
Deze lijst wordt in de plugin (C++) een-op-een overgenomen."""
BASE = "https://geo.rijkswaterstaat.nl/arcgis/rest/services/GDR/fis_vnds/MapServer"
LAGEN = [
    # naam, laag, velden, geometrie, vereenvoudiging (graden; 0 = niet)
    ("vaarwegvak", 58, "id,fairwayid,startjunctionid,endjunctionid,routeid,routekmbegin,routekmend,length", True, 0),
    ("vaarwegjunctie", 24, "id", True, 0),
    ("brug", 3, "id,name,fairwaysectionid,isrsid,operatingtimesid,phonenumber,city,note,routekmbegin,isremotecontrolled", True, 0),
    ("opening", 15, "id,name,parentid,parentgeotype,fairwaysectionid,type,clearanceheightclosed,heightclosed,width,isrsid,note", True, 0),
    ("sluis", 64, "id,name,fairwaysectionid,isrsid,operatingtimesid,phonenumber,city,note,routekmbegin,isremotecontrolled", True, 0.0002),
    ("sluiskolk", 65, "id,name,parentid,fairwaysectionid,length,width,gatewidth,isrsid,note", False, 0),
    ("max_afmeting", 37, "id,routeid,routekmbegin,routekmend,generallength,generalwidth,generalheight,generaldepth,note", False, 0),
    ("meldpunt", 14, "parentid,vhfchannels", False, 0),
    ("vaarweg", 55, "id,name", False, 0),
    ("vts_sector", 67, "id,name,vhfchannel,headofficeid", True, 0.0005),
    ("vts_centrale", 28, "id,name,telephonenumber", False, 0),
    ("isrs", 9, "id,code", False, 0),
]
PAGINA = 2000


def url(laag, velden, geom, vereenvoudig, offset):
    import urllib.parse
    p = {"where": "1=1", "outFields": velden, "returnGeometry": "true" if geom else "false",
         "outSR": 4326, "f": "geojson" if geom else "json", "resultOffset": offset,
         "resultRecordCount": PAGINA, "orderByFields": "objectid"}
    if geom:
        p["geometryPrecision"] = 6
        if vereenvoudig:
            p["maxAllowableOffset"] = vereenvoudig
    return f"{BASE}/{laag}/query?" + urllib.parse.urlencode(p)
