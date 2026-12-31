// Vaarroute plugin: vaarwegnetwerk en routeplanner (overgezet uit router.py).
// License: GPLv3+
#include "netwerk.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <wx/dir.h>
#include <queue>

#include <wx/datetime.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/jsonreader.h>
#include <wx/jsonval.h>

#define U(s) wxString::FromUTF8(s)

namespace {

const double GEEN = -1;

double Num(wxJSONValue v, double standaard = GEEN) {
  if (v.IsDouble()) return v.AsDouble();
  if (v.IsInt()) return v.AsInt();
  if (v.IsUInt()) return v.AsUInt();
  if (v.IsLong()) return (double)v.AsLong();
  if (v.IsInt64()) return (double)v.AsInt64();
  return standaard;
}

long Id(wxJSONValue v) { return (long)Num(v, 0); }

wxString Str(wxJSONValue v) { return v.IsString() ? v.AsString() : wxString(); }

LL Punt2(wxJSONValue c) { return LL{Num(c[0], 0), Num(c[1], 0)}; }

std::vector<LL> Lijn(wxJSONValue c) {
  std::vector<LL> uit;
  for (int i = 0; i < c.Size(); i++) uit.push_back(Punt2(c[i]));
  return uit;
}

/// Representatief punt: het punt zelf, of het gemiddelde van de buitenring.
LL XY(wxJSONValue g) {
  wxString t = Str(g["type"]);
  if (t == "Point") return Punt2(g["coordinates"]);
  wxJSONValue ring = t == "Polygon" ? g["coordinates"][0] : g["coordinates"][0][0];
  LL m;
  int n = ring.Size();
  for (int i = 0; i < n; i++) {
    LL p = Punt2(ring[i]);
    m.lon += p.lon / n;
    m.lat += p.lat / n;
  }
  return m;
}

/// Alle features van een laag (alle pagina's), met eigenschappen en geometrie.
bool Features(const wxString& map, const char* laag,
              const std::function<void(wxJSONValue&, wxJSONValue&)>& doe, wxString* fout) {
  bool iets = false;
  for (int pagina = 0;; pagina++) {
    wxString pad = map + wxFileName::GetPathSeparator() + wxString::Format("%s.%d.json", laag, pagina);
    if (!wxFileExists(pad)) break;
    wxFFile f(pad, "rb");
    wxString tekst;
    if (!f.IsOpened() || !f.ReadAll(&tekst, wxConvUTF8)) {
      if (fout) *fout = "Kan niet lezen: " + pad;
      return false;
    }
    wxJSONReader lezer;
    wxJSONValue j;
    lezer.Parse(tekst, &j);
    wxJSONValue fs = j["features"];
    for (int i = 0; i < fs.Size(); i++) {
      wxJSONValue feat = fs[i];
      wxJSONValue props = feat.HasMember("properties") ? feat["properties"] : feat["attributes"];
      wxJSONValue geom = feat["geometry"];
      doe(props, geom);
    }
    iets = true;
  }
  if (!iets && fout) *fout = wxString("Geen gegevens voor ") + laag;
  return iets;
}

const std::map<wxString, wxString>& TypeNamen() {
  static const std::map<wxString, wxString> t = {
      {"VST", "vast"},          {"OPH", "ophaalbrug"},         {"BC", "basculebrug"},
      {"DR", "draaibrug"},      {"HEF", "hefbrug"},            {"KLP", "klapbrug"},
      {"ROL", "rolbrug"},       {"OKW", "keersluis/kering"},   {"DOP", "dubbele ophaalbrug"},
      {"DBC", "dubbele basculebrug"}, {"DDR", "dubbele draaibrug"}, {"PON", "pontonbrug"},
      {"PDR", "pontondraaibrug"}};
  return t;
}

wxString TypeNaam(const wxString& t) {
  auto it = TypeNamen().find(t);
  return it == TypeNamen().end() ? t : it->second;
}

wxString G(double v) {  // korte getalweergave zoals Python %g
  wxString s = wxString::Format("%g", v);
  s.Replace(".", ",");
  return s;
}

const char* BUITEN_GEBRUIK[] = {"niet meer bediend",          "buiten gebruik",
                                "buiten dienst",              "permanent gesloten",
                                "gesloten voor de scheepvaart", "gesloten voor scheepvaart"};

bool BuitenGebruik(const wxString& note) {
  wxString t = note.Lower();
  for (auto k : BUITEN_GEBRUIK)
    if (t.Contains(k)) return true;
  return false;
}

bool InRing(double x, double y, const std::vector<LL>& r) {
  bool binnen = false;
  for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
    if (((r[i].lat > y) != (r[j].lat > y)) &&
        x < (r[j].lon - r[i].lon) * (y - r[i].lat) / (r[j].lat - r[i].lat) + r[i].lon)
      binnen = !binnen;
  }
  return binnen;
}


// --- bedieningstijden -------------------------------------------------------

wxDateTime Pasen(int j) {
  int a = j % 19, b = j / 100, c = j % 100, d = b / 4, e = b % 4, f = (b + 8) / 25;
  int g = (b - f + 1) / 3, h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4;
  int l = (32 + 2 * e + 2 * i - h - k) % 7, m = (a + 11 * h + 22 * l) / 451;
  int maand = (h + l - 7 * m + 114) / 31, dag = (h + l - 7 * m + 114) % 31 + 1;
  return wxDateTime(dag, (wxDateTime::Month)(maand - 1), j);
}

bool IsFeestdag(const wxDateTime& d) {
  int j = d.GetYear();
  wxDateTime p = Pasen(j);
  for (int n : {0, 1, 39, 49, 50})
    if (d.IsSameDate(p + wxDateSpan::Days(n))) return true;
  int m = d.GetMonth(), dag = d.GetDay();
  if ((m == 0 && dag == 1) || (m == 11 && (dag == 25 || dag == 26))) return true;
  wxDateTime kd(27, wxDateTime::Apr, j);  // Koningsdag; op zondag een dag eerder
  if (kd.GetWeekDay() == wxDateTime::Sun) kd -= wxDateSpan::Day();
  if (d.IsSameDate(kd)) return true;
  return j % 5 == 0 && m == 4 && dag == 5;  // Bevrijdingsdag (lustrum)
}

/// Zinnen van een toelichting (niet splitsen na "tel." of "nr.").
wxArrayString Zinnen(const wxString& t) {
  wxArrayString uit;
  wxString zin;
  for (size_t i = 0; i < t.length(); i++) {
    zin += t[i];
    bool einde = t[i] == '.' && (i + 1 == t.length() || t[i + 1] == ' ');
    if (einde) {
      wxString l = zin.Lower();
      if (l.EndsWith("tel.") || l.EndsWith("nr.") || l.EndsWith("ca.") || l.EndsWith("o.a."))
        einde = false;
    }
    if (einde || i + 1 == t.length()) {
      zin = zin.Strip(wxString::both);
      while (zin.Replace("  ", " ")) {
      }
      if (!zin.IsEmpty()) uit.Add(zin);
      zin.clear();
    }
  }
  return uit;
}

wxString FeestNaam(const wxDateTime& d) {
  wxDateTime p = Pasen(d.GetYear());
  if (d.IsSameDate(p) || d.IsSameDate(p + wxDateSpan::Day())) return "Pasen";
  if (d.IsSameDate(p + wxDateSpan::Days(39))) return "Hemelvaart";
  if (d.IsSameDate(p + wxDateSpan::Days(49)) || d.IsSameDate(p + wxDateSpan::Days(50)))
    return "Pinksteren";
  if (d.GetMonth() == 0) return "Nieuwjaar";
  if (d.GetMonth() == 11) return "Kerst";
  if (d.GetMonth() == 3) return "Koningsdag";
  if (d.GetMonth() == 4) return "Bevrijdingsdag";
  return "feestdag";
}

wxString Klok(int min) { return wxString::Format("%02d:%02d", min / 60, min % 60); }

wxString CodeTekst(const wxString& c) {
  static const std::map<wxString, const char*> t = {
      {"VERZ", "op verzoek"},     {"BVAF", "vooraf aanvragen"}, {"ZELF", "zelfbediening"},
      {"KONV", "in konvooi"},     {"OPEN", "staat open"},       {"RECR", "alleen recreatievaart"},
      {"BERP", "op afroep"},      {"KAN", "kan bediend worden"}, {"ETAA", "op ETA"},
      {"FACO", "facultatief"}};
  auto it = t.find(c);
  return it == t.end() ? wxString() : U(it->second);
}

const char* MND[12] = {"jan", "feb", "mrt", "apr", "mei", "jun",
                       "jul", "aug", "sep", "okt", "nov", "dec"};
const char* WDAG[7] = {"ma", "di", "wo", "do", "vr", "za", "zo"};

wxString KorteDatum(const wxDateTime& d) {
  return wxString::Format("%d %s", d.GetDay(), MND[d.GetMonth()]);
}

wxString Reeks(const wxDateTime& a, const wxDateTime& b) {
  if (a.IsSameDate(b)) return KorteDatum(a);
  if (a.GetMonth() == b.GetMonth())
    return wxString::Format("%d", a.GetDay()) + U("–") + KorteDatum(b);
  return KorteDatum(a) + U(" – ") + KorteDatum(b);
}

int Weekdag(const wxDateTime& d) { return ((int)d.GetWeekDay() + 6) % 7; }  // ma = 0

/// "ma–vr", "za, zo", "ma–wo, vr"
wxString Weekdagen(unsigned bits) {
  wxString uit;
  for (int d = 0; d < 7;) {
    if (!(bits & (1u << d))) {
      d++;
      continue;
    }
    int e = d;
    while (e + 1 < 7 && (bits & (1u << (e + 1)))) e++;
    if (!uit.IsEmpty()) uit += ", ";
    uit += e - d >= 2 ? wxString(WDAG[d]) + U("–") + WDAG[e]
           : e > d    ? wxString(WDAG[d]) + ", " + WDAG[e]
                      : wxString(WDAG[d]);
    d = e + 1;
  }
  return uit;
}

/// Eerste telefoonnummer in een tekst, bijv. "071-5219675" of "088 - 619 12 55".
wxString Telefoonnummer(const wxString& t) {
  for (size_t i = 0; i < t.length(); i++) {
    if (t[i] != '0' || (i > 0 && wxIsdigit(t[i - 1]))) continue;
    wxString n;
    int cijfers = 0;
    size_t k = i;
    for (; k < t.length() && cijfers < 10; k++) {
      wxUniChar c = t[k];
      if (wxIsdigit(c)) {
        cijfers++;
        n += c;
      } else if (c == ' ' || c == '-' || c == 0x2013) {
        if (!n.IsEmpty() && wxIsdigit(n.Last())) n += c == ' ' ? ' ' : '-';
      } else {
        break;
      }
    }
    if (cijfers == 10 && !(k < t.length() && wxIsdigit(t[k]))) return n.Trim();
  }
  return "";
}

}  // namespace

double Haversine(const LL& a, const LL& b) {
  const double r = 6371.0, d = M_PI / 180.0;
  double p1 = a.lat * d, p2 = b.lat * d, dp = p2 - p1, dl = (b.lon - a.lon) * d;
  double h = std::sin(dp / 2) * std::sin(dp / 2) +
             std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
  return 2 * r * std::asin(std::sqrt(std::min(1.0, h)));
}

// ---------------------------------------------------------------------------
// Inlezen

bool Netwerk::Laad(const wxString& map, wxString* fout, const wxString& extra) {
  // elke laag uit de eigen map en, zo aanwezig, uit de extra map (EuRIS)
  auto Alle = [&](const char* laag, const std::function<void(wxJSONValue&, wxJSONValue&)>& doe,
                  wxString* f) {
    bool ok = Features(map, laag, doe, f);
    if (!extra.IsEmpty() && wxDirExists(extra)) Features(extra, laag, doe, nullptr);
    return ok;
  };
  m_grens = 0;
  m_vak.clear();
  m_adj.clear();
  m_knoop.clear();
  m_bruggen.clear();
  m_openingen.clear();
  m_sluizen.clear();
  m_kolken.clear();
  m_maxdim.clear();
  m_vaarwegen.clear();
  m_vhf.clear();
  m_sectoren.clear();

  bool ok = Alle("vaarwegvak", [&](wxJSONValue& p, wxJSONValue& g) {
    if (g.IsNull()) return;
    Vak v;
    v.id = Id(p["id"]);
    v.fairway = Id(p["fairwayid"]);
    v.start = Id(p["startjunctionid"]);
    v.eind = Id(p["endjunctionid"]);
    v.routeid = Id(p["routeid"]);
    v.kmb = Num(p["routekmbegin"], 0);
    v.kme = Num(p["routekmend"], 0);
    v.cemt = Str(p["cemt"]);
    v.euris = Str(p["bron"]) == "EuRIS" || v.id >= EURIS_ID0;
    v.zonder_objecten = p["zonder_objecten"].IsBool() && p["zonder_objecten"].AsBool();
    if (Str(g["type"]) == "LineString") {
      v.lijn = Lijn(g["coordinates"]);
    } else {
      wxJSONValue delen = g["coordinates"];
      for (int i = 0; i < delen.Size(); i++) {
        auto d = Lijn(delen[i]);
        v.lijn.insert(v.lijn.end(), d.begin(), d.end());
      }
    }
    if (v.lijn.size() < 2) return;
    for (size_t i = 0; i + 1 < v.lijn.size(); i++) v.km += Haversine(v.lijn[i], v.lijn[i + 1]);
    m_adj[v.start].push_back({v.eind, v.id});
    m_adj[v.eind].push_back({v.start, v.id});
    m_vak[v.id] = std::move(v);
  }, fout);
  if (!ok) return false;

  ok = Alle("vaarwegjunctie", [&](wxJSONValue& p, wxJSONValue& g) {
    m_knoop[Id(p["id"])] = Punt2(g["coordinates"]);
  }, fout);
  if (!ok) return false;
  if (!extra.IsEmpty()) SluitGrenzenAan();

  auto kunstwerk = [&](wxJSONValue& p, wxJSONValue& g) {
    Kunstwerk k;
    k.id = Id(p["id"]);
    k.vak = Id(p["fairwaysectionid"]);
    k.isrs = Id(p["isrsid"]);
    k.bediening = Id(p["operatingtimesid"]);
    k.naam = Str(p["name"]);
    k.telefoon = Str(p["phonenumber"]);
    k.plaats = Str(p["city"]);
    k.note = Str(p["note"]);
    k.km = Num(p["routekmbegin"], 0);
    wxString afstand = Str(p["isremotecontrolled"]);
    k.op_afstand = afstand == "Yes" || (p["isremotecontrolled"].IsBool() && p["isremotecontrolled"].AsBool());
    k.xy = XY(g);
    return k;
  };
  ok = Alle("brug", [&](wxJSONValue& p, wxJSONValue& g) {
    Kunstwerk k = kunstwerk(p, g);
    if (m_vak.count(k.vak)) m_bruggen[k.vak][k.id] = k;
  }, fout);
  if (!ok) return false;
  ok = Alle("sluis", [&](wxJSONValue& p, wxJSONValue& g) {
    Kunstwerk k = kunstwerk(p, g);
    if (m_vak.count(k.vak)) m_sluizen[k.vak][k.id] = k;
  }, fout);
  if (!ok) return false;

  ok = Alle("opening", [&](wxJSONValue& p, wxJSONValue& g) {
    Opening o;
    o.id = Id(p["id"]);
    o.parent = Id(p["parentid"]);
    o.vak = Id(p["fairwaysectionid"]);
    o.isrs = Id(p["isrsid"]);
    o.naam = Str(p["name"]);
    o.type = Str(p["type"]);
    o.parenttype = Str(p["parentgeotype"]);
    o.note = Str(p["note"]);
    o.hoogte = Num(p["clearanceheightclosed"]);
    o.breedte = Num(p["width"]);
    o.xy = XY(g);
    m_openingen[o.vak][{o.parenttype, o.parent}].push_back(o);
  }, fout);
  if (!ok) return false;

  ok = Alle("sluiskolk", [&](wxJSONValue& p, wxJSONValue&) {
    Kolk k;
    k.id = Id(p["id"]);
    k.parent = Id(p["parentid"]);
    k.vak = Id(p["fairwaysectionid"]);
    k.isrs = Id(p["isrsid"]);
    k.naam = Str(p["name"]);
    k.lengte = Num(p["length"]);
    k.breedte = Num(p["width"]);
    k.deurbreedte = Num(p["gatewidth"]);
    m_kolken[k.vak].push_back(k);
  }, fout);
  if (!ok) return false;

  ok = Alle("max_afmeting", [&](wxJSONValue& p, wxJSONValue&) {
    MaxAfmeting m;
    m.routeid = Id(p["routeid"]);
    m.kmb = Num(p["routekmbegin"], 0);
    m.kme = Num(p["routekmend"], 0);
    m.lengte = Num(p["generallength"]);
    m.breedte = Num(p["generalwidth"]);
    m.hoogte = Num(p["generalheight"]);
    m.diepgang = Num(p["generaldepth"]);
    m_maxdim[m.routeid].push_back(m);
  }, fout);
  if (!ok) return false;

  ok = Alle("vaarweg", [&](wxJSONValue& p, wxJSONValue&) {
    m_vaarwegen[Id(p["id"])] = Str(p["name"]);
  }, fout);
  if (!ok) return false;

  Alle("meldpunt", [&](wxJSONValue& p, wxJSONValue&) {
    wxString k = Str(p["vhfchannels"]);  // JSON-tekst, bijv. ["18","20"]
    wxJSONReader lezer;
    wxJSONValue lijst;
    if (k.IsEmpty() || lezer.Parse(k, &lijst) > 0) return;
    wxArrayString& doel = m_vhf[Id(p["parentid"])];
    for (int i = 0; i < lijst.Size(); i++) {
      wxString kanaal = lijst[i].IsString() ? lijst[i].AsString()
                                            : wxString::Format("%d", (int)Num(lijst[i], 0));
      if (doel.Index(kanaal) == wxNOT_FOUND) doel.Add(kanaal);
    }
  }, nullptr);

  std::unordered_map<long, std::pair<wxString, wxString>> posten;
  Alle("vts_centrale", [&](wxJSONValue& p, wxJSONValue&) {
    posten[Id(p["id"])] = {Str(p["name"]), Str(p["telephonenumber"])};
  }, nullptr);
  Alle("vts_sector", [&](wxJSONValue& p, wxJSONValue& g) {
    Sectorvlak s;
    s.naam = Str(p["name"]);
    s.kanaal = Str(p["vhfchannel"]);
    if (s.kanaal.IsEmpty() && !p["vhfchannel"].IsNull())
      s.kanaal = wxString::Format("%d", (int)Num(p["vhfchannel"], 0));
    auto post = posten.find(Id(p["headofficeid"]));
    if (post != posten.end()) {
      s.post = post->second.first;
      s.telefoon = post->second.second;
    }
    wxString t = Str(g["type"]);
    wxJSONValue c = g["coordinates"];
    auto polygoon = [&](wxJSONValue pg) {
      std::vector<std::vector<LL>> ringen;
      for (int r = 0; r < pg.Size(); r++) ringen.push_back(Lijn(pg[r]));
      for (const auto& q : ringen[0]) {
        s.minx = std::min(s.minx, q.lon);
        s.maxx = std::max(s.maxx, q.lon);
        s.miny = std::min(s.miny, q.lat);
        s.maxy = std::max(s.maxy, q.lat);
      }
      s.polygonen.push_back(ringen);
    };
    if (t == "Polygon")
      polygoon(c);
    else if (t == "MultiPolygon")
      for (int i = 0; i < c.Size(); i++) polygoon(c[i]);
    if (!s.polygonen.empty()) m_sectoren.push_back(s);
  }, nullptr);

  // ISRS-codes (voor de scheepvaartberichten; optioneel)
  m_isrs_code.clear();
  m_code_vak.clear();
  Alle("isrs", [&](wxJSONValue& p, wxJSONValue&) {
    wxString c = Str(p["code"]);
    if (!c.IsEmpty()) m_isrs_code[Id(p["id"])] = c;
  }, nullptr);
  auto code = [&](long isrs, long vak, int soort) {
    auto it = m_isrs_code.find(isrs);
    if (isrs && it != m_isrs_code.end()) m_code_vak.insert({it->second, {vak, soort, isrs}});
  };
  for (const auto& kv : m_bruggen)
    for (const auto& b : kv.second) code(b.second.isrs, kv.first, 0);
  for (const auto& kv : m_openingen)
    for (const auto& g : kv.second)
      for (const auto& o : g.second) code(o.isrs, kv.first, 1);
  for (const auto& kv : m_sluizen)
    for (const auto& b : kv.second) code(b.second.isrs, kv.first, 2);
  for (const auto& kv : m_kolken)
    for (const auto& k : kv.second) code(k.isrs, kv.first, 3);

  // bedieningstijden (dataservice; optioneel)
  m_regimes.clear();
  for (int pagina = 0;; pagina++) {
    wxString pad = map + wxFileName::GetPathSeparator() + wxString::Format("bediening.%d.json", pagina);
    if (!wxFileExists(pad)) break;
    wxFFile f(pad, "rb");
    wxString tekst;
    if (!f.IsOpened() || !f.ReadAll(&tekst, wxConvUTF8)) break;
    wxJSONReader lezer;
    wxJSONValue j;
    lezer.Parse(tekst, &j);
    wxJSONValue res = j["Result"];
    for (int i = 0; i < res.Size(); i++) {
      wxJSONValue o = res[i];
      Regime r;
      r.naam = Str(o["Name"]);
      r.note = Str(o["Note"]);
      r.aanmelden = (int)Num(o["SignInPeriod"], 0);
      wxJSONValue per = o["OperatingPeriods"];
      for (int k = 0; k < per.Size(); k++) {
        wxJSONValue pk = per[k];
        Bedienperiode bp;
        bp.start = Str(pk["Start"]);
        bp.eind = Str(pk["End"]);
        bp.note = Str(pk["Note"]);
        wxJSONValue rg = pk["OperatingRules"];
        for (int m = 0; m < rg.Size(); m++) {
          wxJSONValue x = rg[m];
          Bedienregel b;
          const double NUL = 946681200000.0;  // 1-1-2000 00:00 CET: tijden zijn op die dag
          b.van = (int)std::lround((Num(x["From"], NUL) - NUL) / 60000.0);
          b.tot = (int)std::lround((Num(x["To"], NUL) - NUL) / 60000.0);
          b.van = std::max(0, std::min(b.van, 24 * 60));
          b.tot = std::max(0, std::min(b.tot, 24 * 60));
          if (b.tot >= 24 * 60 - 1) b.tot = 24 * 60;
          static const char* DAG[7] = {"IsMonday", "IsTuesday", "IsWednesday", "IsThursday",
                                       "IsFriday", "IsSaturday", "IsSunday"};
          for (int d = 0; d < 7; d++)
            if (x[DAG[d]].IsBool() && x[DAG[d]].AsBool()) b.dagen |= 1u << d;
          b.feestdag = x["IsHoliday"].IsBool() && x["IsHoliday"].AsBool();
          b.code = Str(x["Recommendation"]);
          bp.regels.push_back(b);
        }
        r.perioden.push_back(bp);
      }
      long id = Id(o["Id"]);
      if (id) m_regimes[id] = std::move(r);
    }
  }
  return true;
}

wxArrayString Netwerk::Vaarwegnamen() const {
  std::set<wxString> namen;
  for (const auto& kv : m_vaarwegen)
    if (!kv.second.IsEmpty()) namen.insert(kv.second);
  wxArrayString uit;
  for (const auto& n : namen) uit.Add(n);
  return uit;
}

wxString Netwerk::Vaarwegnaam(long vak) const {
  auto v = m_vak.find(vak);
  if (v == m_vak.end()) return "vaarweg";
  auto n = m_vaarwegen.find(v->second.fairway);
  return n == m_vaarwegen.end() || n->second.IsEmpty() ? wxString("vaarweg") : n->second;
}

// ---------------------------------------------------------------------------
// Beoordeling per vak


void Netwerk::Beoordeel(const Vak& v, const Schip& s, bool* ok, std::vector<Punt>* punten) const {
  *ok = true;
  // maximale afmetingen op het traject
  auto md = m_maxdim.find(v.routeid);
  if (md != m_maxdim.end()) {
    for (const auto& m : md->second) {
      if (m.kme < v.kmb || m.kmb > v.kme) continue;
      struct {
        double grens, maat;
        const char* wat;
      } maten[] = {{m.lengte, s.lengte, "lengte"},
                   {m.breedte, s.breedte, "breedte"},
                   {m.diepgang, s.diepgang, "diepgang"},
                   {m.hoogte, s.Laagst(), "hoogte"}};
      if (m.hoogte >= 0 && m.hoogte >= s.Laagst() && m.hoogte < s.hoogte) {
        Punt p;  // alleen met gestreken mast/tent
        p.soort = Punt::TRAJECT;
        p.status = Punt::KRUIP;
        p.vak = v.id;
        p.hoogte = m.hoogte;
        p.naam = Vaarwegnaam(v.id) + ": max. hoogte " + G(m.hoogte) + " m";
        p.xy = v.lijn[v.lijn.size() / 2];
        punten->push_back(p);
      }
      for (const auto& x : maten) {
        if (x.grens >= 0 && x.grens < x.maat) {
          *ok = false;
          Punt p;
          p.soort = Punt::TRAJECT;
          p.status = Punt::BLOKKEERT;
          p.naam = Vaarwegnaam(v.id) + ": max. " + x.wat + " " + G(x.grens) + " m";
          p.xy = v.lijn[v.lijn.size() / 2];
          punten->push_back(p);
        }
      }
    }
  }

  // bruggen: per brug moet minstens één opening passen
  std::set<long> gezien;
  auto bruggen = m_bruggen.find(v.id);
  auto ops_vak = m_openingen.find(v.id);
  if (ops_vak != m_openingen.end()) {
    for (const auto& kv : ops_vak->second) {
      long pid = kv.first.second;
      const auto& ops = kv.second;
      gezien.insert(pid);
      // per opening: wat is er nodig? lager getal = beter
      //  0 vrij (past met staande mast), 1 kruiphoogte, 2 krap, 3 kruiphoogte en krap,
      //  4 hoogte onbekend (vast), 5 moet open
      const Opening* beste = nullptr;
      int beste_rang = 99;
      const double hs = s.hoogte, hk = s.Laagst(), mh = s.marge_hoogte;
      for (const auto& o : ops) {
        double breed = o.breedte >= 0 ? o.breedte : 99;
        if (breed < s.breedte + s.marge_breedte) continue;
        bool vast = o.type == "VST";
        double h = o.hoogte;
        // 2,92 m is een vulwaarde in FIS (o.a. alle aquaducten): onbekend
        if (std::fabs(h - 2.92) < 1e-6) h = GEEN;
        if (o.naam.Lower().Contains("aquaduct")) {
          h = 99;
          vast = true;
        }
        int rang;
        if (h < 0)
          rang = vast ? 4 : 5;
        else if (h >= hs + mh)
          rang = 0;
        else if (hk < hs && h >= hk + mh)
          rang = 1;
        else if (h >= hs)
          rang = 2;  // kan niet lager: krap
        else if (h >= hk)
          rang = 3;
        else if (vast)
          continue;  // past niet
        else
          rang = 5;
        if (rang < beste_rang) {
          beste = &o;
          beste_rang = rang;
        }
      }
      const Kunstwerk* brug = nullptr;
      if (bruggen != m_bruggen.end()) {
        auto b = bruggen->second.find(pid);
        if (b != bruggen->second.end()) brug = &b->second;
      }
      Punt p;
      p.soort = Punt::BRUG;
      p.vak = v.id;
      p.object = brug;
      p.naam = brug && !brug->naam.IsEmpty() ? brug->naam : ops[0].naam;
      for (const auto& o : ops) p.openingen.push_back(&o);
      if (!beste) {
        *ok = false;
        const Opening* hoogste = &ops[0];
        double hb = -1, maxb = 0;
        for (const auto& o : ops) {
          double w = std::max(0.0, o.hoogte) + (o.type != "VST" ? 99 : 0);
          if (w > hb) {
            hb = w;
            hoogste = &o;
          }
          maxb = std::max(maxb, o.breedte);
        }
        p.status = Punt::BLOKKEERT;
        p.xy = ops[0].xy;
        p.isrs = ops[0].isrs;
        p.hoogte = hoogste->hoogte;
        p.breedte = maxb;
        p.type = hoogste->type;
      } else {
        static const Punt::Status RANG[] = {Punt::VRIJ, Punt::KRUIP, Punt::KRAP,
                                            Punt::KRUIP, Punt::ONBEKEND, Punt::MOET_OPEN};
        p.status = RANG[beste_rang];
        p.krap = beste_rang == 3;
        p.xy = beste->xy;
        p.isrs = beste->isrs;
        p.type = beste->type;
        p.hoogte = beste->hoogte;
        p.breedte = beste->breedte;
      }
      punten->push_back(p);
    }
  }
  if (bruggen != m_bruggen.end()) {
    for (const auto& kv : bruggen->second) {
      if (gezien.count(kv.first)) continue;
      Punt p;
      p.soort = Punt::BRUG;
      p.status = Punt::ONBEKEND;
      p.vak = v.id;
      p.object = &kv.second;
      p.naam = kv.second.naam;
      p.xy = kv.second.xy;
      p.isrs = kv.second.isrs;
      punten->push_back(p);
    }
  }

  // sluizen: minstens één kolk op dit vak moet passen
  auto sluizen = m_sluizen.find(v.id);
  if (sluizen != m_sluizen.end()) {
    static const std::vector<Kolk> geen;
    auto kv_kolken = m_kolken.find(v.id);
    const auto& kolken = kv_kolken == m_kolken.end() ? geen : kv_kolken->second;
    for (const auto& kv : sluizen->second) {
      const Kunstwerk& sl = kv.second;
      std::vector<const Kolk*> eigen;
      for (const auto& k : kolken)
        if (k.parent == sl.id) eigen.push_back(&k);
      if (eigen.empty())
        for (const auto& k : kolken) eigen.push_back(&k);
      bool past = false;
      for (const Kolk* k : eigen) {
        double breed = -1;
        for (double x : {k->breedte, k->deurbreedte})
          if (x >= 0) breed = breed < 0 ? x : std::min(breed, x);
        if ((k->lengte < 0 || k->lengte >= s.lengte) &&
            (breed < 0 || breed >= s.breedte + s.marge_breedte)) {
          past = true;
          break;
        }
      }
      bool buiten = BuitenGebruik(sl.note);
      bool blokkeert = (!eigen.empty() && !past) || buiten;
      if (blokkeert) *ok = false;
      Punt p;
      p.soort = Punt::SLUIS;
      p.vak = v.id;
      p.object = &sl;
      p.naam = sl.naam;
      p.xy = sl.xy;
      p.isrs = sl.isrs;
      p.kolken = eigen;
      p.status = blokkeert ? Punt::BLOKKEERT : eigen.empty() ? Punt::ONBEKEND : Punt::VRIJ;
      if (buiten) p.reden = "buiten gebruik: " + sl.note;
      punten->push_back(p);
    }
  }
}

// ---------------------------------------------------------------------------
// Routeberekening

long Netwerk::Snap(const LL& p, double* afstand) const {
  long beste = 0;
  double bd = 1e18;
  for (const auto& kv : m_knoop) {
    if (!m_adj.count(kv.first)) continue;
    double d = Haversine(kv.second, p);
    if (d < bd) {
      bd = d;
      beste = kv.first;
    }
  }
  if (afstand) *afstand = bd;
  return beste;
}

std::vector<std::pair<long, long>> Netwerk::Dijkstra(
    long a, long b, const std::set<long>& toegestaan, const std::unordered_map<long, double>& straf,
    const std::unordered_map<long, double>& extra) const {
  std::unordered_map<long, double> dist{{a, 0.0}};
  std::unordered_map<long, std::pair<long, long>> vorige;  // knoop -> (vorige knoop, vak)
  using E = std::pair<double, long>;
  std::priority_queue<E, std::vector<E>, std::greater<E>> pq;
  pq.push({0.0, a});
  while (!pq.empty()) {
    auto [d, u] = pq.top();
    pq.pop();
    if (u == b) break;
    if (d > dist[u]) continue;
    auto adj = m_adj.find(u);
    if (adj == m_adj.end()) continue;
    for (const auto& [w, vid] : adj->second) {
      if (!toegestaan.count(vid)) continue;
      auto st = straf.find(vid);
      auto ex = extra.find(vid);
      double nd = d + (m_vak.at(vid).km + (ex == extra.end() ? 0 : ex->second)) *
                          (st == straf.end() ? 1.0 : st->second);
      auto it = dist.find(w);
      if (it == dist.end() || nd < it->second) {
        dist[w] = nd;
        vorige[w] = {u, vid};
        pq.push({nd, w});
      }
    }
  }
  std::vector<std::pair<long, long>> pad;  // (knoop waar het vak begint, vak)
  if (a == b) return pad;
  if (!vorige.count(b)) return {{-1, -1}};  // niet bereikbaar
  for (long n = b; n != a;) {
    auto [u, vid] = vorige[n];
    pad.push_back({u, vid});
    n = u;
  }
  std::reverse(pad.begin(), pad.end());
  return pad;
}

std::unordered_map<long, double> Netwerk::Afstanden(long a, const std::set<long>& toegestaan) const {
  std::unordered_map<long, double> dist{{a, 0.0}};
  using E = std::pair<double, long>;
  std::priority_queue<E, std::vector<E>, std::greater<E>> pq;
  pq.push({0.0, a});
  while (!pq.empty()) {
    auto [d, u] = pq.top();
    pq.pop();
    if (d > dist[u]) continue;
    auto adj = m_adj.find(u);
    if (adj == m_adj.end()) continue;
    for (const auto& [w, vid] : adj->second) {
      if (!toegestaan.count(vid)) continue;
      double nd = d + m_vak.at(vid).km;
      auto it = dist.find(w);
      if (it == dist.end() || nd < it->second) {
        dist[w] = nd;
        pq.push({nd, w});
      }
    }
  }
  return dist;
}

std::set<long> Netwerk::VaarwegVakken(const wxString& naam) const {
  wxString n = naam.Lower();
  std::set<long> ids;
  for (const auto& kv : m_vaarwegen)
    if (kv.second.Lower() == n) ids.insert(kv.first);
  if (ids.empty())
    for (const auto& kv : m_vaarwegen)
      if (kv.second.Lower().Contains(n)) ids.insert(kv.first);
  std::set<long> uit;
  for (const auto& kv : m_vak)
    if (ids.count(kv.second.fairway)) uit.insert(kv.first);
  return uit;
}

/// Knoop op de vaarweg, zo dicht mogelijk bij het midden ervan, bereikbaar vanaf a.
long Netwerk::ViaKnoop(long a, const wxString& naam, const std::set<long>& toegestaan) const {
  std::set<long> kand;
  double sx = 0, sy = 0;
  long n = 0;
  for (long vid : VaarwegVakken(naam)) {
    if (!toegestaan.count(vid)) continue;
    const Vak& v = m_vak.at(vid);
    kand.insert(v.start);
    kand.insert(v.eind);
    for (const auto& p : v.lijn) {
      sx += p.lon;
      sy += p.lat;
      n++;
    }
  }
  if (kand.empty() || n == 0) return -1;
  LL mid{sx / n, sy / n};
  auto da = Afstanden(a, toegestaan);
  long beste = -1;
  double bd = 1e18;
  for (long k : kand) {
    if (!da.count(k) || !m_knoop.count(k)) continue;
    double d = Haversine(m_knoop.at(k), mid);
    if (d < bd) {
      bd = d;
      beste = k;
    }
  }
  return beste;
}

std::vector<Gevonden> Netwerk::Routes(const LL& van, const LL& naar, const Schip& s,
                                      const std::vector<LL>& via,
                                      const wxArrayString& via_vaarweg, int n, bool filter,
                                      const std::map<long, std::vector<Punt>>* blok,
                                      const wxDateTime* eerste, const wxDateTime* laatste) const {
  std::map<const Kunstwerk*, bool> dicht;  // geen bediening in de hele reisperiode
  // beoordeling van alle vakken voor dit schip
  std::unordered_map<long, std::pair<bool, std::vector<Punt>>> oordeel;
  std::unordered_map<long, double> extra;
  std::set<long> toegestaan;
  for (const auto& kv : m_vak) {
    auto& o = oordeel[kv.first];
    Beoordeel(kv.second, s, &o.first, &o.second);
    if (eerste && laatste)
      for (auto& q : o.second) {
        if (!q.object || (q.status != Punt::MOET_OPEN && q.soort != Punt::SLUIS)) continue;
        auto d = dicht.find(q.object);
        if (d == dicht.end())
          d = dicht.insert({q.object, Bedienstand(q, *eerste, *laatste, s).Dicht()}).first;
        if (!d->second) continue;
        o.first = false;
        q.status = Punt::BLOKKEERT;
        q.reden = eerste->IsSameDate(*laatste)
                      ? U("geen bediening op ") + KorteDatum(*eerste)
                      : U("geen bediening in de reisperiode");
      }
    if (blok) {  // de hele reisperiode dicht volgens een scheepvaartbericht
      auto b = blok->find(kv.first);
      if (b != blok->end()) {
        // is q (een punt op het vak) het object van bericht-punt p?
        auto zelfde = [](const Punt& q, const Punt& p) {
          if (!p.isrs) return false;
          if (q.isrs == p.isrs || (q.object && q.object->isrs == p.isrs)) return true;
          for (const Opening* op : q.openingen)
            if (op->isrs == p.isrs) return true;
          for (const Kolk* k : q.kolken)
            if (k->isrs == p.isrs) return true;
          return false;
        };
        for (const auto& p : b->second) {
          bool moet_open = p.isrs == 0, al = false;
          for (const auto& q : o.second)
            if (zelfde(q, p)) moet_open |= q.status == Punt::MOET_OPEN;
          // 'geen bediening' van een brug telt alleen als die voor dit schip open moet
          if (p.type == "NOSERV" && p.soort == Punt::BRUG && !moet_open) continue;
          o.first = false;
          for (auto& q : o.second)  // het object zelf staat er al: dat blokkeert nu
            if (zelfde(q, p)) {
              q.status = Punt::BLOKKEERT;
              q.reden = p.reden;
              al = true;
            }
          if (!al) o.second.push_back(p);
        }
      }
    }
    int open = 0, onbekend = 0;
    for (const auto& p : o.second) {
      if (p.status == Punt::MOET_OPEN) open++;
      if (HoogteOnzeker(p)) onbekend++;
    }
    // elke brug die open moet telt als 1 km extra: een vrije doorvaart wint;
    // een brug waar niets van bekend is als 25 km: liever niet als het anders kan
    if (open || onbekend) extra[kv.first] = 1.0 * open + 25.0 * onbekend;
    // zonder filter (er is geen route die past): een vak dat niet past telt als
    // 1000 km omvaren, zodat alleen onvermijdelijke bezwaren op de route komen
    if (!o.first && !filter) extra[kv.first] += 1000.0;
    if (o.first || !filter) toegestaan.insert(kv.first);
  }

  std::vector<long> knopen;
  knopen.push_back(Snap(van));
  for (const auto& v : via) knopen.push_back(Snap(v));
  knopen.push_back(Snap(naar));
  for (const auto& naam : via_vaarweg) {
    long k = ViaKnoop(knopen[knopen.size() - 2], naam, toegestaan);
    if (k >= 0) knopen.insert(knopen.end() - 1, k);
  }
  std::unordered_map<long, double> straf;
  for (const auto& naam : via_vaarweg)
    for (long vid : VaarwegVakken(naam)) straf[vid] = 0.2;  // sterke voorkeur

  std::vector<std::vector<std::pair<long, long>>> gevonden;
  for (int poging = 0; poging < 15; poging++) {
    std::vector<std::pair<long, long>> pad;
    bool mislukt = false;
    for (size_t i = 0; i + 1 < knopen.size(); i++) {
      // niet hetzelfde stuk terugvaren na een via-punt
      auto st = straf;
      for (const auto& e : pad) st[e.second] = (st.count(e.second) ? st[e.second] : 1.0) * 20;
      auto deel = Dijkstra(knopen[i], knopen[i + 1], toegestaan, st, extra);
      if (!deel.empty() && deel[0].first == -1) {
        mislukt = true;
        break;
      }
      pad.insert(pad.end(), deel.begin(), deel.end());
    }
    if (mislukt || pad.empty()) break;
    std::set<long> deze;
    for (const auto& e : pad) deze.insert(e.second);
    bool nieuw = true;
    for (const auto& g : gevonden) {
      size_t gedeeld = 0;
      for (const auto& e : g) gedeeld += deze.count(e.second);
      if ((double)gedeeld / pad.size() > 0.6) {
        nieuw = false;
        break;
      }
    }
    if (nieuw) {
      gevonden.push_back(pad);
      if ((int)gevonden.size() == n) break;
    }
    for (const auto& e : pad) straf[e.second] = (straf.count(e.second) ? straf[e.second] : 1.0) * 3.0;
  }

  std::vector<Gevonden> uit;
  for (const auto& pad : gevonden) {
    Gevonden g;
    for (const auto& [u, vid] : pad) {
      const Vak& v = m_vak.at(vid);
      g.vakken.push_back(vid);
      g.km += v.km;
      std::vector<LL> c = v.lijn;
      // Richting van het vak: sluit aan op het eind van de lijn tot nu toe;
      // voor het eerste vak het knooppunt waar we het vak in varen.
      // (Kopie, geen verwijzing: met MSVC wees een verwijzing hier soms naar
      // een opgeruimde tijdelijke waarde, waardoor vakken verkeerd om kwamen.)
      LL ref = c.front();
      if (!g.lijn.empty())
        ref = g.lijn.back();
      else if (m_knoop.count(u))
        ref = m_knoop.at(u);
      if (Haversine(c.front(), ref) > Haversine(c.back(), ref)) std::reverse(c.begin(), c.end());
      g.lijn.insert(g.lijn.end(), g.lijn.empty() ? c.begin() : c.begin() + 1, c.end());
      const auto& o = oordeel.at(vid);
      if (!o.first) g.passeerbaar = false;
      for (const auto& p : o.second) g.punten.push_back({p, 0.0});
    }
    // afstand langs de route per punt
    std::vector<double> cum(g.lijn.size(), 0.0);
    for (size_t i = 1; i < g.lijn.size(); i++) cum[i] = cum[i - 1] + Haversine(g.lijn[i - 1], g.lijn[i]);
    for (auto& pa : g.punten) {
      double bd = 1e18;
      size_t bi = 0;
      for (size_t i = 0; i < g.lijn.size(); i++) {
        double d = Haversine(g.lijn[i], pa.first.xy);
        if (d < bd) {
          bd = d;
          bi = i;
        }
      }
      pa.second = cum[bi];
    }
    std::stable_sort(g.punten.begin(), g.punten.end(),
                     [](const auto& a, const auto& b) { return a.second < b.second; });
    uit.push_back(std::move(g));
  }
  return uit;
}

// ---------------------------------------------------------------------------
// Van gevonden routes naar een Reis

std::vector<Sector> Netwerk::SectorenLangs(const std::vector<LL>& lijn) const {
  std::vector<Sector> uit;
  std::map<size_t, Sector> open;
  double km = 0;
  for (size_t i = 0; i < lijn.size(); i++) {
    if (i) km += Haversine(lijn[i - 1], lijn[i]);
    const LL& p = lijn[i];
    std::set<size_t> nu;
    for (size_t j = 0; j < m_sectoren.size(); j++) {
      const auto& s = m_sectoren[j];
      if (p.lon < s.minx || p.lon > s.maxx || p.lat < s.miny || p.lat > s.maxy) continue;
      bool binnen = false;
      for (const auto& pg : s.polygonen) {
        if (!InRing(p.lon, p.lat, pg[0])) continue;
        bool gat = false;
        for (size_t r = 1; r < pg.size(); r++)
          if (InRing(p.lon, p.lat, pg[r])) gat = true;
        if (!gat) binnen = true;
      }
      if (!binnen) continue;
      nu.insert(j);
      if (!open.count(j)) {
        Sector sec;
        sec.naam = s.naam;
        sec.kanaal = s.kanaal;
        sec.post = s.post;
        sec.telefoon = s.telefoon;
        sec.van_km = km;
        open[j] = sec;
      }
    }
    for (auto it = open.begin(); it != open.end();) {
      if (!nu.count(it->first)) {
        it->second.tot_km = km;
        uit.push_back(it->second);
        it = open.erase(it);
      } else {
        ++it;
      }
    }
  }
  for (auto& kv : open) {
    kv.second.tot_km = km;
    uit.push_back(kv.second);
  }
  std::sort(uit.begin(), uit.end(), [](const Sector& a, const Sector& b) { return a.van_km < b.van_km; });
  return uit;
}

void Netwerk::ObjectKaart(const Punt& p, Object* o) const {
  auto voeg = [&](const wxString& k, const wxString& v) {
    if (!v.IsEmpty()) o->kaart.emplace_back(k, v);
  };
  if (p.soort != Punt::BRUG && !p.type.IsEmpty()) voeg("Type", TypeNaam(p.type));
  if (p.soort == Punt::BRUG && p.openingen.size() > 1) {
    wxString t;
    for (const Opening* op : p.openingen) {
      if (op->hoogte < 0 || op->breedte < 0) continue;
      if (!t.IsEmpty()) t += "; ";
      t += TypeNaam(op->type) + " H " + G(op->hoogte) + " m B " + G(op->breedte) + " m";
    }
    voeg("Openingen", t);
  }
  if (p.soort == Punt::SLUIS) {
    wxString t;
    for (const Kolk* k : p.kolken) {
      double b = -1;
      for (double x : {k->breedte, k->deurbreedte})
        if (x > 0) b = b < 0 ? x : std::min(b, x);
      if (k->lengte <= 0 || b <= 0) continue;
      if (!t.IsEmpty()) t += "; ";
      t += k->naam + ": " + G(k->lengte) + U(" × ") + G(b) + " m";
    }
    voeg("Kolken", t.IsEmpty() ? wxString("maten onbekend") : t);
  }
  if (p.object) {
    auto kan = m_vhf.find(p.object->id);
    if (kan != m_vhf.end()) voeg("Marifoon", "VHF " + wxJoin(kan->second, ','));
    voeg("Telefoon", p.object->telefoon);
    if (p.object->op_afstand) voeg("Bediening", "op afstand");
    voeg("Opmerking", p.object->note);
    voeg("Plaats", p.object->plaats);
  }
  if (!p.reden.IsEmpty()) voeg("Let op", p.reden);
  voeg("Vaarweg", Vaarwegnaam(p.vak));
}

// ---------------------------------------------------------------------------
// Bedieningstijden in de reisperiode

bool Netwerk::OpDag(const Regime& r, const wxDateTime& dag, std::vector<Bedienregel>* tijden,
                    wxString* periode_note, int* periode) const {
  tijden->clear();
  if (periode) *periode = -1;
  wxString md = wxString::Format("%02d%02d", dag.GetMonth() + 1, dag.GetDay());
  bool feest = IsFeestdag(dag);
  unsigned bit = 1u << Weekdag(dag);
  for (size_t pi = 0; pi < r.perioden.size(); pi++) {
    const auto& per = r.perioden[pi];
    bool in = per.start <= per.eind ? (per.start <= md && md <= per.eind)
                                    : (md >= per.start || md <= per.eind);
    if (!in) continue;
    *periode_note = per.note;
    if (periode) *periode = (int)pi;
    std::vector<const Bedienregel*> regels;
    for (const auto& rg : per.regels)
      if (feest ? rg.feestdag : (rg.dagen & bit) != 0) regels.push_back(&rg);
    if (feest && regels.empty())  // geen aparte feestdagregel: gewone weekdag
      for (const auto& rg : per.regels)
        if (rg.dagen & bit) regels.push_back(&rg);
    for (const auto* rg : regels)
      if (rg->code != "GEEN") tijden->push_back(*rg);
    std::sort(tijden->begin(), tijden->end(),
              [](const Bedienregel& a, const Bedienregel& b) { return a.van < b.van; });
    return true;
  }
  periode_note->clear();
  return true;
}

Netwerk::BedienStand Netwerk::Bedienstand(const Punt& p, const wxDateTime& a0,
                                          const wxDateTime& b0, const Schip& s) const {
  BedienStand st;
  if (!p.object || !p.object->bediening) return st;
  auto it = m_regimes.find(p.object->bediening);
  if (it == m_regimes.end()) return st;
  const Regime& r = it->second;
  st.gevonden = true;
  wxDateTime a = a0.IsValid() ? a0 : wxDateTime::Today(), b = b0.IsValid() ? b0 : a;
  if (b < a) b = a;
  if ((b - a).GetDays() > 92) b = a + wxDateSpan::Days(92);
  const int vv = s.vaar_van, vt = s.vaar_tot > s.vaar_van ? s.vaar_tot : 24 * 60;

  wxDateTime reeks_van;
  int reeks = 0;
  bool reeks_werkdag = false;  // zit er een werkdag in de reeks (dus niet alleen weekend)?
  auto sluit = [&]() {
    if (reeks >= 2 && reeks_werkdag && reeks > st.dicht_dagen) {
      st.dicht_dagen = reeks;
      st.dicht_van = reeks_van;
      st.dicht_tot = reeks_van + wxDateSpan::Days(reeks - 1);
    }
    reeks = 0;
    reeks_werkdag = false;
  };
  for (wxDateTime d = a; d <= b; d += wxDateSpan::Day()) {
    std::vector<Bedienregel> t;
    wxString pn;
    int per = -1;
    OpDag(r, d, &t, &pn, &per);
    pn.Replace("\n", " ");
    pn = pn.Strip(wxString::both);
    if (!pn.IsEmpty() && !st.notes.Contains(pn)) st.notes += " " + pn;
    wxString tekst;
    bool open = false;
    for (const auto& rg : t) {
      if (!tekst.IsEmpty()) tekst += ", ";
      tekst += rg.van == 0 && rg.tot >= 24 * 60 ? wxString("hele dag")
                                                : Klok(rg.van) + U("–") + Klok(rg.tot);
      wxString c = CodeTekst(rg.code);
      if (!c.IsEmpty()) tekst += " (" + c + ")";
      st.codes.insert(rg.code);
      // bediening die (deels) binnen het vaarvenster valt
      if (rg.code != "GEEN" && rg.van < vt && rg.tot > vv) open = true;
    }
    if (t.empty()) {
      tekst = "geen bediening";
      // eerste zin van de toelichting, bijv. "Alleen bediening voor vergunninghouders."
      wxString zin = pn;
      for (size_t k = 0; k + 1 < zin.length(); k++) {  // tot de eerste ". " (niet na "tel")
        if (zin[k] != '.' || zin[k + 1] != ' ') continue;
        if (k >= 3 && zin.Mid(k - 3, 3).Lower() == "tel") continue;
        zin = zin.Left(k);
        break;
      }
      if (zin.EndsWith(".")) zin.RemoveLast();
      if (!zin.IsEmpty() && zin.length() <= 120) tekst += U(" – ") + zin;
    } else if (!open) {
      tekst += U(" (buiten vaartijd)");
    }
    if (!open) {
      st.geen++;
      if (reeks == 0) reeks_van = d;
      reeks++;
      if (Weekdag(d) < 5 && !IsFeestdag(d)) reeks_werkdag = true;
      if (IsFeestdag(d)) reeks_werkdag = true;  // feestdagen tellen wel als afwijkend
    } else {
      sluit();
    }
    st.dagen.push_back({d, tekst, per, IsFeestdag(d), open});
  }
  sluit();

  // moet er gebeld of aangevraagd worden?
  // Sterk: aanmeldtermijn, code 'vooraf aanvragen'/'op afroep', of 'afroep'/'van tevoren'.
  // Anders alleen als de toelichting om aanvragen vraagt én er een nummer in staat
  // (aanmelden via de marifoon of 'buiten bedientijden op aanvraag' is gewone bediening).
  wxString tekst_regime = r.note + " " + st.notes;
  wxString alles = (r.naam + " " + tekst_regime + " " + p.object->note).Lower();
  st.sterk = r.aanmelden > 0 || st.codes.count("BVAF") || st.codes.count("BERP");
  for (const char* k : {"afroep", "tevoren", "te voren"})
    if (alles.Contains(k)) st.sterk = true;
  st.tel = Telefoonnummer(tekst_regime);
  for (const char* k : {"aanvraag", "aanvragen", "aanmelding", "aanmelden", "op verzoek"})
    if (tekst_regime.Lower().Contains(k)) st.vraagt = true;
  st.aanvragen = st.sterk || (st.vraagt && !st.tel.IsEmpty());
  st.buiten = BuitenGebruik(alles);
  st.geen_tijden = alles.Contains("geen bedientijden beschikbaar");
  if (st.tel.IsEmpty()) st.tel = p.object->telefoon;
  st.regime_note = !r.note.IsEmpty();
  return st;
}

bool Netwerk::BedienStand::Dicht() const {
  if (!gevonden || dagen.empty() || geen < (int)dagen.size()) return false;
  if (buiten) return true;
  // op aanvraag of met een nummer om te bellen: niet dicht, wel actie (zie Bediening)
  return !(aanvragen || vraagt || ((!tel.IsEmpty() || regime_note) && !geen_tijden));
}

void Netwerk::Bediening(const Punt& p, const wxString& start, const wxString& eind,
                        const Schip& s, Object* o) const {
  if (!p.object || !p.object->bediening) return;
  auto it = m_regimes.find(p.object->bediening);
  if (it == m_regimes.end()) return;
  const Regime& r = it->second;

  wxDateTime a, b;
  if (!a.ParseISODate(start)) a = wxDateTime::Today();
  if (!b.ParseISODate(eind) || b < a) b = a;
  BedienStand st = Bedienstand(p, a, b, s);
  const auto& dagen = st.dagen;
  const std::set<wxString>& codes = st.codes;
  const wxString& notes = st.notes;
  const int geen = st.geen;
  const int n = (int)dagen.size();

  // Bedieningstijden per periode van het jaar, de dagen onder elkaar.
  // Regels "label\ttijden": het paneel lijnt de tijden uit.
  auto tijden_tekst = [](std::vector<const Bedienregel*> rg) {
    std::sort(rg.begin(), rg.end(),
              [](const Bedienregel* a, const Bedienregel* b) { return a->van < b->van; });
    wxString t;
    for (const auto* x : rg) {
      if (x->code == "GEEN") continue;
      if (!t.IsEmpty()) t += ", ";
      t += x->van == 0 && x->tot >= 24 * 60 ? wxString("hele dag")
                                            : Klok(x->van) + U("–") + Klok(x->tot);
      wxString c = CodeTekst(x->code);
      if (!c.IsEmpty()) t += " (" + c + ")";
    }
    return t.IsEmpty() ? wxString("geen bediening") : t;
  };
  auto md_tekst = [](const wxString& md) {
    long m = 0, d = 0;
    md.Left(2).ToLong(&m);
    md.Mid(2, 2).ToLong(&d);
    if (m < 1 || m > 12) return md;
    return wxString::Format("%ld %s", d, MND[m - 1]);
  };
  // Perioden met dezelfde weekdagtabel worden samengevoegd; korte perioden
  // (rond feestdagen, hooguit 3 dagen) worden uitzonderingen op een datum.
  struct Blok {
    wxString start, eind;
    wxString wd[7];
    wxArrayString uitz;  // "label\ttekst"
  };
  std::vector<Blok> blokken;
  std::vector<int> blok_van(r.perioden.size(), -1);
  const int jaar = a.GetYear();
  auto datum = [&](const wxString& md) {
    long m = 1, d = 1;
    md.Left(2).ToLong(&m);
    md.Mid(2, 2).ToLong(&d);
    if (m < 1 || m > 12) m = 1;
    return wxDateTime((wxDateTime::wxDateTime_t)std::max(1L, std::min(d, 31L)),
                      (wxDateTime::Month)(m - 1), jaar);
  };
  auto dagnr = [](const wxString& md) {  // ongeveer dag van het jaar, om te vergelijken
    long m = 1, d = 1;
    md.Left(2).ToLong(&m);
    md.Mid(2, 2).ToLong(&d);
    return (int)(m * 31 + d);
  };
  std::vector<Blok> per_blok(r.perioden.size());
  std::vector<size_t> lang, kort;
  for (size_t pi = 0; pi < r.perioden.size(); pi++) {
    const auto& per = r.perioden[pi];
    Blok& b = per_blok[pi];
    b.start = per.start;
    b.eind = per.eind;
    for (int d = 0; d < 7; d++) {
      std::vector<const Bedienregel*> rg;
      for (const auto& x : per.regels)
        if (x.dagen & (1u << d)) rg.push_back(&x);
      b.wd[d] = tijden_tekst(rg);
    }
    bool is_kort = per.start <= per.eind && dagnr(per.eind) - dagnr(per.start) <= 2;
    (is_kort && r.perioden.size() > 1 ? kort : lang).push_back(pi);
  }
  auto zelfde = [](const Blok& x, const Blok& y) {
    for (int d = 0; d < 7; d++)
      if (x.wd[d] != y.wd[d]) return false;
    return true;
  };
  std::sort(lang.begin(), lang.end(),
            [&](size_t x, size_t y) { return r.perioden[x].start < r.perioden[y].start; });
  for (size_t pi : lang) {
    if (!blokken.empty() && zelfde(blokken.back(), per_blok[pi])) {
      blokken.back().eind = per_blok[pi].eind;
    } else {
      blokken.push_back(per_blok[pi]);
    }
    blok_van[pi] = (int)blokken.size() - 1;
  }
  // over de jaarwisseling: laatste en eerste blok gelijk -> samen
  if (blokken.size() > 1 && zelfde(blokken.front(), blokken.back())) {
    blokken.back().eind = blokken.front().eind;
    blokken.erase(blokken.begin());
    for (auto& bv : blok_van)
      bv = bv == 0 ? (int)blokken.size() - 1 : bv - 1;
  }
  // korte perioden: uitzondering bij het blok dat er net voor eindigt
  for (size_t pi : kort) {
    const auto& per = r.perioden[pi];
    int beste = 0, beste_afstand = 1 << 20;
    for (size_t k = 0; k < blokken.size(); k++) {
      const Blok& bk = blokken[k];
      bool binnen = bk.start <= bk.eind ? (bk.start <= per.start && per.start <= bk.eind)
                                        : (per.start >= bk.start || per.start <= bk.eind);
      int afstand = binnen ? -1 : (dagnr(per.start) - dagnr(bk.eind) + 400) % 400;
      if (afstand < beste_afstand) {
        beste_afstand = afstand;
        beste = (int)k;
      }
    }
    if (blokken.empty()) break;
    Blok& bl = blokken[beste];
    blok_van[pi] = beste;
    for (wxDateTime d = datum(per.start); d <= datum(per.eind); d += wxDateSpan::Day()) {
      wxString t = per_blok[pi].wd[Weekdag(d)];
      if (t == bl.wd[Weekdag(d)]) continue;
      wxString label = KorteDatum(d) + (IsFeestdag(d) ? " (" + FeestNaam(d) + ")" : wxString());
      bl.uitz.Add("    " + label + "\t" + t);
    }
  }
  // feestdagen in de reisperiode met een eigen regel (IsHoliday)
  for (size_t pi = 0; pi < r.perioden.size(); pi++) {
    std::vector<const Bedienregel*> feestregels;
    for (const auto& x : r.perioden[pi].regels)
      if (x.feestdag) feestregels.push_back(&x);
    if (feestregels.empty() || blok_van[pi] < 0) continue;
    Blok& bl = blokken[blok_van[pi]];
    wxString ft = tijden_tekst(feestregels);
    wxDateTime van_f, tot_f;
    auto sluit = [&]() {
      if (!van_f.IsValid()) return;
      wxString regel = "    " + Reeks(van_f, tot_f) + " (" + FeestNaam(van_f) + ")\t" + ft;
      if (bl.uitz.Index(regel) == wxNOT_FOUND) bl.uitz.Add(regel);
      van_f = wxDateTime();
    };
    for (const auto& dg : dagen) {
      if (dg.periode != (int)pi || !dg.feest || bl.wd[Weekdag(dg.d)] == ft) {
        sluit();
        continue;
      }
      if (van_f.IsValid() && dg.d.IsSameDate(tot_f + wxDateSpan::Day()) && FeestNaam(dg.d) == FeestNaam(van_f))
        tot_f = dg.d;
      else {
        sluit();
        van_f = tot_f = dg.d;
      }
    }
    sluit();
  }
  for (const auto& bl : blokken) {
    if (blokken.size() == 1 && bl.start == "0101" && bl.eind == "1231")
      o->wanneer.Add("Hele jaar");
    else
      o->wanneer.Add(md_tekst(bl.start) + " t/m " + md_tekst(bl.eind));
    wxArrayString volgorde;  // geen std::vector<wxString> (linkfout wx 3.3)
    std::map<wxString, unsigned> bits;
    for (int d = 0; d < 7; d++) {
      if (!bits.count(bl.wd[d])) volgorde.Add(bl.wd[d]);
      bits[bl.wd[d]] |= 1u << d;
    }
    for (const auto& t : volgorde)
      o->wanneer.Add("    " + (bits[t] == 0x7F ? wxString("elke dag") : Weekdagen(bits[t])) +
                     "\t" + t);
    for (const auto& u : bl.uitz) o->wanneer.Add(u);
  }

  wxString tekst_regime = r.note + " " + notes;
  bool aanvragen = st.aanvragen, vraagt = st.vraagt, buiten = st.buiten;
  bool geen_tijden = st.geen_tijden;
  wxString tel = st.tel;

  wxString wat;
  int laag = 0;
  bool bellen = false;
  if (geen == n) {
    if (!buiten && (aanvragen || vraagt || ((!tel.IsEmpty() || !r.note.IsEmpty()) && !geen_tijden))) {
      wat = U("Alleen op aanvraag – bellen");
      bellen = true;
    } else {
      wat = buiten ? U("Buiten gebruik") : U("Geen bediening in de reisperiode");
    }
    laag = 1;
  } else if (aanvragen) {
    wat = U("Bediening op aanvraag – bellen");
    laag = 1;
    bellen = true;
  } else if (st.dicht_dagen >= 2 && !vraagt) {
    // meer dan een weekend achter elkaar dicht: daar kun je vast komen te liggen
    wat = U("Geen bediening ") + Reeks(st.dicht_van, st.dicht_tot);
    laag = 1;
  } else if (geen > 0 && !vraagt && n <= 3) {
    // korte reis: dat het een dag dicht is, is het melden waard
    wat = U("Niet elke dag bediend");
    laag = 2;
  }
  if (bellen) {
    if (r.aanmelden > 0) wat += wxString::Format(U(" · %d uur van tevoren"), r.aanmelden);
    if (!tel.IsEmpty()) wat += U(" · tel. ") + tel;
  }
  if (laag) {
    if (o->laag == 0 || laag < o->laag) o->laag = laag;
    o->melding = o->melding.IsEmpty() ? wat : o->melding + U(" · ") + wat;
  }
  if (bellen) {
    wxString aanvraag = tel.IsEmpty() ? wxString("bellen") : U("tel. ") + tel;
    if (r.aanmelden > 0) aanvraag += wxString::Format(U(", %d uur van tevoren"), r.aanmelden);
    o->kaart.insert(o->kaart.begin(), {"Aanvragen", aanvraag});
  }
  // toelichting: dubbele zinnen weg, 'op afstand' ervoor, bovenaan de kaart
  wxString ruw = tekst_regime;
  ruw.Replace("\n", " ");
  wxString toelichting;
  std::set<wxString> gehad;
  for (wxString zin : Zinnen(ruw)) {
    // zelfde woorden (in welke volgorde ook) = dezelfde zin
    wxArrayString w = wxSplit(zin.Lower(), ' ');
    for (auto& x : w) x = x.Strip(wxString::both).Lower();
    w.Sort();
    wxString sleutel;
    std::set<wxString> uniek(w.begin(), w.end());
    for (const auto& x : uniek) {
      wxString k;
      for (auto c : x)
        if (wxIsalnum(c)) k += c;
      if (!k.IsEmpty()) sleutel += k + " ";
    }
    if (!gehad.insert(sleutel).second) continue;
    toelichting += (toelichting.IsEmpty() ? "" : " ") + zin;
  }
  if (toelichting.length() > 400) toelichting = toelichting.Left(400) + U("…");
  if (p.object->op_afstand && !toelichting.Lower().Contains("vanuit"))
    toelichting = toelichting.IsEmpty() ? wxString("Op afstand bediend.")
                                        : "Op afstand bediend. " + toelichting;
  for (auto it = o->kaart.begin(); it != o->kaart.end(); ++it)
    if (it->first == "Bediening") {
      o->kaart.erase(it);
      break;
    }
  if (!toelichting.IsEmpty()) o->kaart.insert(o->kaart.begin(), {"Bediening", toelichting});
}

Reis Netwerk::Plan(const LL& van, const LL& naar, const Schip& s, const std::vector<LL>& via,
                   const wxArrayString& via_vaarweg, const wxString& start,
                   const wxString& eind) const {
  Reis reis;
  reis.start = start;
  reis.eind = eind;
  reis.gemaakt = wxDateTime::Now().FormatISOCombined();
  const wxString maal = U(" × ");
  reis.schip = Getal(s.lengte, 2) + maal + Getal(s.breedte, 2) + maal + Getal(s.hoogte, 2) + " m";
  if (s.KanStrijken()) reis.schip += " (kruiphoogte " + Getal(s.Laagst(), 2) + " m)";

  // reisperiode, voor de scheepvaartberichten
  wxDateTime eerste, laatste;
  if (!eerste.ParseISODate(start)) eerste = wxDateTime::Today();
  if (!laatste.ParseISODate(eind)) laatste = eerste;
  std::map<long, std::vector<Punt>> blok = NtsBlokkades(s, eerste, laatste);

  std::vector<Gevonden> alle = Routes(van, naar, s, via, via_vaarweg, 3, true, &blok, &eerste, &laatste);
  // Geen enkele route past: dan de kortste tonen, met wat er blokkeert.
  if (alle.empty()) alle = Routes(van, naar, s, via, via_vaarweg, 1, false, &blok, &eerste, &laatste);
  // valt de beste route af door een stremming of door geen bediening? Dat uitleggen.
  {
    std::vector<Gevonden> zonder = Routes(van, naar, s, via, via_vaarweg, 1, true);
    std::set<long> gekozen;
    for (const auto& g : alle) gekozen.insert(g.vakken.begin(), g.vakken.end());
    if (!zonder.empty()) {
      std::set<wxString> gemeld;
      for (long vid : zonder[0].vakken) {
        if (gekozen.count(vid)) continue;
        std::vector<Punt> waarom;
        auto b = blok.find(vid);
        if (b != blok.end()) waarom = b->second;
        auto v = m_vak.find(vid);
        if (v != m_vak.end()) {  // geen bediening in de reisperiode
          bool ok = true;
          std::vector<Punt> pt;
          Beoordeel(v->second, s, &ok, &pt);
          for (auto& q : pt)
            if (q.object && (q.status == Punt::MOET_OPEN || q.soort == Punt::SLUIS) &&
                Bedienstand(q, eerste, laatste, s).Dicht()) {
              q.reden = eerste.IsSameDate(laatste) ? U("geen bediening op ") + KorteDatum(eerste)
                                                   : U("geen bediening in de reisperiode");
              waarom.push_back(q);
            }
        }
        for (const auto& p : waarom) {
          if (!gemeld.insert(p.naam).second) continue;
          wxString vw = Vaarwegnaam(vid);
          reis.afgevallen.Add(U("Een route ") + (vw == "vaarweg" ? wxString() : U("over ") + vw + " ") +
                              U("valt af: ") + p.naam + ", " + p.reden + ".");
        }
      }
    }
  }

  for (const auto& g : alle) {
    Route r;
    r.km = g.km;
    r.status = g.passeerbaar ? "mogelijk" : "niet mogelijk voor dit schip";
    for (long vid : g.vakken) {
      wxString n = Vaarwegnaam(vid);
      if (n != "vaarweg" && r.vaarwegen.Index(n) == wxNOT_FOUND) r.vaarwegen.Add(n);
    }
    // vorm van de route (dun genoeg om snel te tekenen)
    double sinds = 1e9;
    for (size_t i = 0; i < g.lijn.size(); i++) {
      if (i) sinds += Haversine(g.lijn[i - 1], g.lijn[i]);
      if (i == 0 || i + 1 == g.lijn.size() || sinds > 0.03) {
        r.lijn.emplace_back(g.lijn[i].lat, g.lijn[i].lon);
        sinds = 0;
      }
    }
    double totaal = 0;
    r.lijn_km.push_back(0);
    for (size_t i = 1; i < r.lijn.size(); i++) {
      totaal += Haversine(LL{r.lijn[i - 1].second, r.lijn[i - 1].first},
                          LL{r.lijn[i].second, r.lijn[i].first});
      r.lijn_km.push_back(totaal);
    }
    if (totaal > 0)
      for (auto& k : r.lijn_km) k *= r.km / totaal;
    r.marifoon = SectorenLangs(g.lijn);
    {  // zelfde schaal als de objecten (km langs het vaarwegnet)
      double vol = 0;
      for (size_t i = 1; i < g.lijn.size(); i++) vol += Haversine(g.lijn[i - 1], g.lijn[i]);
      if (vol > 0)
        for (auto& m : r.marifoon) {
          m.van_km *= r.km / vol;
          m.tot_km *= r.km / vol;
        }
    }

    int redenen = 0, meer = 0;
    std::set<std::pair<wxString, long>> gezien;
    for (const auto& [p, km] : g.punten) {
      if (p.soort == Punt::TRAJECT && p.status != Punt::BLOKKEERT && p.status != Punt::KRUIP)
        continue;
      if (!gezien.insert({p.naam, std::lround(km * 10)}).second) continue;  // dubbelen
      Object o;
      o.km = km;
      o.naam = p.naam;
      o.soort = p.soort == Punt::SLUIS ? "sluis" : p.soort == Punt::BRUG ? "brug" : "traject";
      static const char* ST[] = {"vrij", "open", "krap", "onbekend", "blokkeert", "kruip"};
      o.status = ST[p.status];
      o.hoogte = std::fabs(p.hoogte - 2.92) < 1e-6 ? -1 : p.hoogte;
      o.breedte = p.breedte;
      if (p.soort == Punt::BRUG) o.type = p.type == "VST" ? wxString("vast") : TypeNaam(p.type);
      o.lat = p.xy.lat;
      o.lon = p.xy.lon;
      if (p.object) {
        auto kan = m_vhf.find(p.object->id);
        if (kan != m_vhf.end()) o.vhf = kan->second;
      }
      if (p.status == Punt::BLOKKEERT) {
        o.laag = 1;
        if (!p.reden.IsEmpty() && p.soort == Punt::BRUG) {
          o.melding = p.reden;
        } else if (p.soort == Punt::BRUG) {
          wxString d;
          if (p.hoogte >= 0 && p.hoogte < s.Laagst() + s.marge_hoogte)
            d = "doorvaarthoogte " + G(p.hoogte) + " m, nodig " + G(s.Laagst() + s.marge_hoogte) +
                " m";
          if (p.breedte > 0 && p.breedte < s.breedte + s.marge_breedte)
            d += (d.IsEmpty() ? "" : ", ") + wxString("breedte ") + G(p.breedte) + " m, nodig " +
                 G(s.breedte + s.marge_breedte) + " m";
          o.melding = d.IsEmpty() ? wxString("geen passende doorvaartopening") : d;
        } else if (p.soort == Punt::SLUIS) {
          o.melding = p.reden.IsEmpty() ? U("geen sluiskolk groot genoeg voor ") + G(s.lengte) +
                                              U(" × ") + G(s.breedte) + " m"
                                        : p.reden;
        } else {
          o.melding = p.reden.IsEmpty() ? wxString("te klein voor dit schip") : p.reden;
        }
        if (redenen < 3)
          r.redenen.Add(o.naam + ": " + o.melding);
        else
          meer++;
        redenen++;
      } else if (p.status == Punt::KRUIP) {
        o.laag = 1;
        o.melding = "Boot op kruiphoogte maken" + U(" · doorvaarthoogte ") + G(p.hoogte) + " m";
        if (p.krap) o.melding += ", krap bij " + G(s.Laagst()) + " m";
      } else if (p.status == Punt::KRAP) {
        o.laag = 2;
        o.melding = "krap: " + G(p.hoogte) + " m bij " + G(s.Laagst()) + " m hoogte";
      } else if (HoogteOnzeker(p)) {
        // geen enkele opening bekend: kan een lage vaste brug zijn (Koepoortsbrug Leiden)
        o.laag = 1;
        o.melding = U("doorvaarthoogte onbekend · geen gegevens over deze brug, vooraf navragen");
      } else if (p.status == Punt::ONBEKEND && p.soort == Punt::BRUG) {
        o.laag = 2;
        wxString k = Spitsklasse(p.vak);
        o.melding = k.IsEmpty() ? wxString("doorvaarthoogte onbekend")
                                : U("doorvaarthoogte onbekend · vaarweg klasse ") + k +
                                      U(" (spitsmaat): meestal 3,50 m of meer");
      }
      // buitenland: beweegbare brug zonder bekende bedieningstijden (sluizen niet:
      // die worden overdag vrijwel altijd bediend, en het zijn er honderden)
      if (p.status == Punt::MOET_OPEN && p.soort == Punt::BRUG && p.object &&
          p.object->id >= EURIS_ID0 && !p.object->bediening && o.laag == 0) {
        o.laag = 2;
        o.melding = U("bedieningstijden onbekend · vooraf navragen");
      }
      ObjectKaart(p, &o);
      if (p.status == Punt::MOET_OPEN || p.soort == Punt::SLUIS) Bediening(p, start, eind, s, &o);
      NtsBijObject(p, &o, &r, s, eerste, laatste);
      r.objecten.push_back(o);
    }
    if (meer) r.redenen.Add(wxString::Format("en nog %d andere", meer));
    // stukken waar EuRIS geen bruggen of sluizen kent (bijv. Wallonië): per stuk één melding
    {
      double km_stuk = 0;
      for (size_t i = 0; i < g.vakken.size(); i++) {
        auto v = m_vak.find(g.vakken[i]);
        if (v == m_vak.end() || !v->second.zonder_objecten) continue;
        bool begin = i == 0 || !m_vak.count(g.vakken[i - 1]) || !m_vak.at(g.vakken[i - 1]).zonder_objecten;
        if (!begin) continue;
        km_stuk = 0;
        for (size_t k = i; k < g.vakken.size() && m_vak.count(g.vakken[k]) &&
                           m_vak.at(g.vakken[k]).zonder_objecten; k++)
          km_stuk += m_vak.at(g.vakken[k]).km;
        const LL& p0 = v->second.lijn.front();
        Object o;
        o.soort = "traject";
        o.status = "onbekend";
        o.naam = Vaarwegnaam(v->first);
        o.lat = p0.lat;
        o.lon = p0.lon;
        o.laag = 1;
        o.melding = wxString::Format(U("geen gegevens over bruggen en sluizen op dit stuk (%.0f km) · vooraf navragen"), km_stuk);
        r.objecten.push_back(o);
      }
    }
    // objecten op dezelfde (vereenvoudigde) lijn projecteren als de scheepspositie
    for (auto& o : r.objecten) {
      double d = 0, k = r.KmLangsRoute(o.lat, o.lon, &d);
      if (d < 0.3) o.km = k;
    }
    std::stable_sort(r.objecten.begin(), r.objecten.end(),
                     [](const Object& a, const Object& b) { return a.km < b.km; });
    NtsTrajecten(&r, s, eerste, laatste);
    // waar de route vastloopt: het eerste object dat niet past
    for (const auto& o : r.objecten)
      if (o.status == "blokkeert") {
        r.vast_km = o.km;
        break;
      }
    reis.routes.push_back(r);
  }
  std::stable_sort(reis.routes.begin(), reis.routes.end(), [](const Route& a, const Route& b) {
    if (a.Mogelijk() != b.Mogelijk()) return a.Mogelijk();
    return a.km < b.km;
  });
  return reis;
}

// ---------------------------------------------------------------------------
// Scheepvaartberichten

wxString Netwerk::IsrsCode(long isrs) const {
  auto it = m_isrs_code.find(isrs);
  return it == m_isrs_code.end() ? wxString() : it->second;
}

namespace {

wxString Schoon(wxString t) {
  t.Replace("\r", " ");
  t.Replace("\t", " ");
  t.Replace("\n", " ");
  while (t.Replace("  ", " ")) {
  }
  return t.Strip(wxString::both);
}

/// Wat een beperking voor dit schip betekent.
/// Wat een beperking voor dit schip betekent. dekking: 0/1/2 (zie NtsDekking),
/// dicht: langste reeks hele vaardagen dicht, dagen: lengte van de reisperiode.
NtsRegel Oordeel(const NtsBericht& b, const NtsObject& obj, const NtsBeperking& l, const Schip& s,
                 bool moet_open, bool sluis, int dekking, const NtsDicht& dicht = NtsDicht(),
                 int dagen = 1) {
  NtsRegel r;
  r.nummer = b.nummer;
  r.wanneer = NtsWanneer(l);
  r.inhoud = Schoon(b.inhoud);
  r.bron = b.bron;
  r.telefoon = b.telefoon;
  double m = l.waarde >= 0 && (l.eenheid == "cm" || l.eenheid.IsEmpty()) ? l.waarde / 100.0 : l.waarde;
  wxString t;
  bool blokkeert = false;
  int ernst = 0;
  auto maat = [&](const char* wat, double nodig) {
    t = wxString(wat) + " " + G(m) + " m";
    if (m >= 0 && m < nodig) {
      t += ", nodig " + G(nodig) + " m";
      blokkeert = true;
    }
  };
  const wxString& c = l.code;
  if (c == "OBSTRU") {
    if (obj.soort == "LKB") {
      t = U("Eén kolk gestremd");
      ernst = 1;
    } else {
      t = "Gestremd";
      blokkeert = true;
    }
  } else if (c == "PAROBS") {
    t = "Gedeeltelijk gestremd";
    ernst = 1;
  } else if (c == "NOSERV") {
    t = "Geen bediening";
    if (moet_open || sluis) blokkeert = true;
  } else if (c == "DELAY") {
    t = "Oponthoud";
    if (l.waarde > 0 && l.eenheid == "h") t += " max. " + G(l.waarde) + (l.waarde == 1 ? " uur" : " uur");
    ernst = 1;
  } else if (c == "CAUTIO") {
    t = "Voorzichtig varen";
    ernst = 1;
  } else if (c == "WAVWAS") {
    t = "Hinderlijke waterbeweging";
    ernst = 1;
  } else if (c == "CLEHEI") {
    maat("Doorvaarthoogte", s.Laagst() + s.marge_hoogte);
  } else if (c == "CLEWID") {
    maat("Doorvaartbreedte", s.breedte + s.marge_breedte);
  } else if (c == "VESBRE") {
    maat("Max. scheepsbreedte", s.breedte);
  } else if (c == "VESLEN" || c == "AVALEN") {
    maat(c == "VESLEN" ? "Max. scheepslengte" : "Beschikbare lengte", s.lengte);
  } else if ((c == "AVADEP" || c == "LEADEP") && l.indicatie == "RED") {
    t = "Minder diepte";
    if (m > 0) t += U(": ") + G(m) + " m minder dan normaal";
    ernst = 1;
  } else if ((c == "AVADEP" || c == "LEADEP") && m > 0 && m > 20) {
    t = "Diepte t.o.v. referentievlak " + G(m) + " m";  // bv. NAP
  } else if (c == "VESDRA" || c == "AVADEP" || c == "LEADEP") {
    maat(c == "VESDRA" ? "Max. diepgang" : "Beschikbare diepte", s.diepgang);
  } else {
    static const std::pair<const char*, const char*> N[] = {
        {"SERVIC", "Aangepaste bediening"}, {"NOLIM", "Mededeling"},
        {"SPEED", "Snelheidsbeperking"},    {"NOMOOR", "Niet afmeren"},
        {"ANCHOR", "Niet ankeren"},         {"PASSIN", "Niet passeren"},
        {"OVRTAK", "Niet oplopen"},         {"NOSHORE", "Niet aan wal"}};
    t = c;
    for (const auto& n : N)
      if (c == n.first) t = U(n.second);
  }
  // oud bericht zonder einddatum (meer dan een jaar): alleen 'let op'
  bool oud = b.van.IsValid() && !b.tot.IsValid() && (wxDateTime::Today() - b.van).GetDays() > 365;
  if (blokkeert) {
    if (dekking >= 2)
      ernst = obj.traject ? 2 : 3;  // stuk vaarweg: ligging onzeker, dus nooit zelf afsluiten
    else if (dicht.dagen >= 2)
      ernst = 2;  // twee of meer hele vaardagen dicht: daar kun je vast komen te liggen
    else
      ernst = dagen <= 2 ? 2 : 1;  // korte reis: telt; lange reis: even wachten
    if (oud) ernst = std::min(ernst, 1);
    r.stremming = ernst >= 2;
  }
  r.ernst = ernst;
  r.tekst = t + (r.wanneer.IsEmpty() ? wxString() : U(" · ") + r.wanneer);
  return r;
}

/// Afstand (km) van een punt tot de lijn van een vak.
double AfstandTotLijn(const std::vector<LL>& lijn, double lat, double lon) {
  double kx = 111.32 * std::cos(lat * M_PI / 180), ky = 110.57, beste = 1e9;
  for (size_t i = 0; i + 1 < lijn.size(); i++) {
    double ax = (lijn[i].lon - lon) * kx, ay = (lijn[i].lat - lat) * ky;
    double bx = (lijn[i + 1].lon - lon) * kx, by = (lijn[i + 1].lat - lat) * ky;
    double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? std::max(0.0, std::min(1.0, -(ax * dx + ay * dy) / l2)) : 0;
    double x = ax + t * dx, y = ay + t * dy;
    beste = std::min(beste, std::sqrt(x * x + y * y));
  }
  return beste;
}

}  // namespace

std::map<long, std::vector<Punt>> Netwerk::NtsBlokkades(const Schip& s, const wxDateTime& eerste,
                                                        const wxDateTime& laatste) const {
  std::map<long, std::vector<Punt>> uit;
  if (!m_nts) return uit;
  for (const auto& b : m_nts->Alle())
    for (const auto& obj : b.objecten)
      for (const auto& l : obj.beperkingen) {
        if (NtsDekking(l, eerste, laatste, s.vaar_van, s.vaar_tot) < 2) continue;
        // kan dit het hele object dichtzetten? ('geen bediening': zie Routes)
        NtsRegel r = Oordeel(b, obj, l, s, true, true, 2);
        if (r.ernst < 3) continue;
        Punt p;
        p.status = Punt::BLOKKEERT;
        p.naam = obj.naam.IsEmpty() ? obj.vaarweg : obj.naam;
        p.reden = r.tekst.Lower().Left(1) + r.tekst.Mid(1) + " (bericht " + b.nummer + ")";
        p.type = l.code == "NOSERV" ? "NOSERV" : wxString();
        std::map<long, long> vakken;  // vak -> isrs-id van het object in de vaarweggegevens
        if (!obj.traject) {
          for (const auto& code : obj.isrs) {
            auto rng = m_code_vak.equal_range(code);
            for (auto it = rng.first; it != rng.second; ++it) {
              vakken[it->second.vak] = it->second.isrs;
              p.soort = it->second.soort >= 2 ? Punt::SLUIS : Punt::BRUG;
            }
          }
        } else {
          p.soort = Punt::TRAJECT;
          for (const auto& pl : obj.plekken)
            for (const auto& kv : m_vak)
              if (AfstandTotLijn(kv.second.lijn, pl.lat, pl.lon) < 0.15) vakken[kv.first] = 0;
        }
        if (!obj.plekken.empty()) p.xy = LL{obj.plekken[0].lon, obj.plekken[0].lat};
        for (const auto& [v, isrs] : vakken) {
          Punt q = p;
          q.vak = v;
          q.isrs = isrs;
          if (q.xy.lat == 0 && m_vak.count(v)) q.xy = m_vak.at(v).lijn[m_vak.at(v).lijn.size() / 2];
          uit[v].push_back(q);
        }
      }
  return uit;
}

void Netwerk::NtsBijObject(const Punt& p, Object* o, Route* r, const Schip& s,
                           const wxDateTime& eerste, const wxDateTime& laatste) const {
  if (!m_nts) return;
  const int dagen = (int)(laatste.GetDateOnly() - eerste.GetDateOnly()).GetDays() + 1;
  std::set<wxString> codes;
  auto voeg = [&](long isrs) {
    wxString c = IsrsCode(isrs);
    if (!c.IsEmpty()) codes.insert(c);
  };
  voeg(p.isrs);
  if (p.object) voeg(p.object->isrs);
  for (const Opening* op : p.openingen) voeg(op->isrs);
  for (const Kolk* k : p.kolken) voeg(k->isrs);
  bool moet_open = p.status == Punt::MOET_OPEN, sluis = p.soort == Punt::SLUIS;
  std::set<std::pair<wxString, wxString>> gezien;
  double uur = 0;
  for (const auto& code : codes)
    for (const auto& [b, obj] : m_nts->Voor(code))
      for (const auto& l : obj->beperkingen) {
        NtsDicht dicht;
        int dekking = NtsDekking(l, eerste, laatste, s.vaar_van, s.vaar_tot, &dicht);
        if (dekking == 0) continue;
        if (!gezien.insert({b->nummer, l.code}).second) continue;
        NtsRegel regel = Oordeel(*b, *obj, l, s, moet_open, sluis, dekking, dicht, dagen);
        o->nts.push_back(regel);
        if (l.code == "DELAY" && l.waarde > 0 && l.eenheid == "h") uur = std::max(uur, l.waarde);
      }
  if (o->nts.empty()) return;
  std::stable_sort(o->nts.begin(), o->nts.end(),
                   [](const NtsRegel& a, const NtsRegel& b) { return a.ernst > b.ernst; });
  const NtsRegel& eerst = o->nts.front();
  if (eerst.ernst >= 2) {
    o->laag = 1;
    if (!o->melding.Contains(eerst.nummer))
      o->melding = eerst.tekst + (o->melding.IsEmpty() ? wxString() : U(" · ") + o->melding);
    if (eerst.stremming && eerst.ernst == 2) r->stremmingen++;
  } else if (eerst.ernst == 1) {
    if (o->laag == 0) o->laag = 2;
    if (o->melding.IsEmpty()) o->melding = eerst.tekst;
  }
  o->oponthoud_uur = uur;
  r->oponthoud_uur += uur;
}

void Netwerk::NtsTrajecten(Route* r, const Schip& s, const wxDateTime& eerste,
                           const wxDateTime& laatste) const {
  if (!m_nts || r->lijn.size() < 2) return;
  const int dagen = (int)(laatste.GetDateOnly() - eerste.GetDateOnly()).GetDays() + 1;
  bool toegevoegd = false;
  std::map<wxString, size_t> per_bericht;  // één regel per bericht
  for (const auto& [b, obj] : m_nts->Trajecten()) {
    // ligt het stuk langs de route?
    double km = -1, lat = 0, lon = 0;
    for (const auto& pl : obj->plekken) {
      double d = 99, k = r->KmLangsRoute(pl.lat, pl.lon, &d);
      if (d < 0.3 && (km < 0 || k < km)) {
        km = k;
        lat = pl.lat;
        lon = pl.lon;
      }
    }
    if (km < 0) continue;
    Object o;
    o.km = km;
    o.lat = lat;
    o.lon = lon;
    o.soort = "traject";
    o.status = "vrij";
    o.naam = obj->naam;
    if (!obj->vaarweg.IsEmpty() && !obj->naam.Contains(obj->vaarweg))
      o.naam = obj->vaarweg + (obj->naam.IsEmpty() ? wxString() : U(" · ") + obj->naam);
    std::set<wxString> gezien;
    for (const auto& l : obj->beperkingen) {
      NtsDicht dicht;
      int dekking = NtsDekking(l, eerste, laatste, s.vaar_van, s.vaar_tot, &dicht);
      if (dekking == 0 || !gezien.insert(l.code).second) continue;
      NtsRegel regel = Oordeel(*b, *obj, l, s, false, false, dekking, dicht, dagen);
      if (regel.ernst >= 1) o.nts.push_back(regel);  // alleen-informatie: geen eigen regel
    }
    if (o.nts.empty()) continue;
    auto al = per_bericht.find(b->nummer);
    if (al != per_bericht.end()) {  // ander stuk van hetzelfde bericht: vroegste plek houden
      Object& eerder = r->objecten[al->second];
      if (km < eerder.km) {
        eerder.km = km;
        eerder.lat = lat;
        eerder.lon = lon;
      }
      continue;
    }
    std::stable_sort(o.nts.begin(), o.nts.end(),
                     [](const NtsRegel& a, const NtsRegel& c) { return a.ernst > c.ernst; });
    o.laag = o.nts.front().ernst >= 2 ? 1 : 2;
    o.melding = o.nts.front().tekst;
    if (o.nts.front().stremming && o.nts.front().ernst == 2) r->stremmingen++;
    for (const auto& l : obj->beperkingen)
      if (l.code == "DELAY" && l.waarde > 0 && l.eenheid == "h" && NtsDekking(l, eerste, laatste, s.vaar_van, s.vaar_tot))
        o.oponthoud_uur += l.waarde;
    r->oponthoud_uur += o.oponthoud_uur;
    per_bericht[b->nummer] = r->objecten.size();
    r->objecten.push_back(o);
    toegevoegd = true;
  }
  if (toegevoegd)
    std::stable_sort(r->objecten.begin(), r->objecten.end(),
                     [](const Object& a, const Object& b) { return a.km < b.km; });
}

// ---------------------------------------------------------------------------
// Grens: het EuRIS-net (buitenland) aan het Nederlandse net knopen. Een los
// eind aan de ene kant wordt verbonden met het dichtstbijzijnde knooppunt aan
// de andere kant, als dat binnen 2 km ligt.

void Netwerk::SluitGrenzenAan() {
  std::map<long, int> graad;
  for (const auto& kv : m_adj) graad[kv.first] = (int)kv.second.size();
  std::vector<long> nl, eu;
  for (const auto& kv : m_knoop) (kv.first >= EURIS_ID0 ? eu : nl).push_back(kv.first);
  if (nl.empty() || eu.empty()) return;
  // grof raster om snel te zoeken
  auto cel = [](const LL& p) { return std::make_pair((int)std::floor(p.lon * 30), (int)std::floor(p.lat * 45)); };
  std::map<std::pair<int, int>, std::vector<long>> r_nl, r_eu;
  for (long k : nl) r_nl[cel(m_knoop[k])].push_back(k);
  for (long k : eu) r_eu[cel(m_knoop[k])].push_back(k);
  long volgende = EURIS_ID0 + 99000000L;  // ids voor de aansluitingen
  std::set<std::pair<long, long>> gemaakt;
  auto zoek = [&](const LL& p, const std::map<std::pair<int, int>, std::vector<long>>& r, double max_km,
                  bool alleen_los) {
    auto c = cel(p);
    long beste = 0;
    double d_beste = max_km;
    for (int dx = -1; dx <= 1; dx++)
      for (int dy = -1; dy <= 1; dy++) {
        auto it = r.find({c.first + dx, c.second + dy});
        if (it == r.end()) continue;
        for (long k : it->second) {
          if (alleen_los && graad[k] > 1) continue;
          double d = Haversine(p, m_knoop[k]);
          if (d < d_beste) {
            d_beste = d;
            beste = k;
          }
        }
      }
    return beste;
  };
  auto verbind = [&](long a, long b) {
    if (!a || !b || gemaakt.count({std::min(a, b), std::max(a, b)})) return;
    gemaakt.insert({std::min(a, b), std::max(a, b)});
    Vak v;
    v.id = volgende++;
    v.start = a;
    v.eind = b;
    v.routeid = v.id;
    v.euris = true;
    v.lijn = {m_knoop[a], m_knoop[b]};
    v.km = Haversine(v.lijn[0], v.lijn[1]);
    v.kme = v.km;
    m_adj[a].push_back({b, v.id});
    m_adj[b].push_back({a, v.id});
    m_vak[v.id] = std::move(v);
    graad[a]++;
    graad[b]++;
    m_grens++;
  };
  // los eind in het buitenland: eerst een los Nederlands eind zoeken, anders een knooppunt
  for (long k : eu) {
    if (graad[k] != 1) continue;
    long n = zoek(m_knoop[k], r_nl, 2.0, true);
    if (!n) n = zoek(m_knoop[k], r_nl, 0.5, false);
    verbind(k, n);
  }
  // en andersom: een los Nederlands eind vlak bij het buitenlandse net
  for (long k : nl) {
    if (graad[k] != 1) continue;
    long e = zoek(m_knoop[k], r_eu, 2.0, true);
    if (!e) e = zoek(m_knoop[k], r_eu, 0.5, false);
    verbind(k, e);
  }
}

bool Netwerk::HoogteOnzeker(const Punt& p) const {
  if (p.soort != Punt::BRUG || p.status != Punt::ONBEKEND || !p.object) return false;
  if (p.openingen.empty()) return true;  // niets bekend (bijv. Koepoortsbrug Leiden)
  // buitenland: hoogte onbekend; op een vaarweg van spitsmaat is dat meestal goed
  auto v = m_vak.find(p.vak);
  return v != m_vak.end() && v->second.euris && Spitsklasse(p.vak).IsEmpty();
}

wxString Netwerk::Spitsklasse(long vak) const {
  auto v = m_vak.find(vak);
  if (v == m_vak.end()) return wxString();
  wxString k = v->second.cemt.Upper();
  if (k.IsEmpty() || k == "0" || k.StartsWith("RA") || k == "NULL") return wxString();
  return v->second.cemt;
}
