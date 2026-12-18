// Vaarroute plugin: vaarwegnetwerk en routeplanner (overgezet uit router.py).
// License: GPLv3+
#include "netwerk.h"

#include <algorithm>
#include <cmath>
#include <functional>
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

bool Netwerk::Laad(const wxString& map, wxString* fout) {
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

  bool ok = Features(map, "vaarwegvak", [&](wxJSONValue& p, wxJSONValue& g) {
    if (g.IsNull()) return;
    Vak v;
    v.id = Id(p["id"]);
    v.fairway = Id(p["fairwayid"]);
    v.start = Id(p["startjunctionid"]);
    v.eind = Id(p["endjunctionid"]);
    v.routeid = Id(p["routeid"]);
    v.kmb = Num(p["routekmbegin"], 0);
    v.kme = Num(p["routekmend"], 0);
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

  ok = Features(map, "vaarwegjunctie", [&](wxJSONValue& p, wxJSONValue& g) {
    m_knoop[Id(p["id"])] = Punt2(g["coordinates"]);
  }, fout);
  if (!ok) return false;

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
  ok = Features(map, "brug", [&](wxJSONValue& p, wxJSONValue& g) {
    Kunstwerk k = kunstwerk(p, g);
    if (m_vak.count(k.vak)) m_bruggen[k.vak][k.id] = k;
  }, fout);
  if (!ok) return false;
  ok = Features(map, "sluis", [&](wxJSONValue& p, wxJSONValue& g) {
    Kunstwerk k = kunstwerk(p, g);
    if (m_vak.count(k.vak)) m_sluizen[k.vak][k.id] = k;
  }, fout);
  if (!ok) return false;

  ok = Features(map, "opening", [&](wxJSONValue& p, wxJSONValue& g) {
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

  ok = Features(map, "sluiskolk", [&](wxJSONValue& p, wxJSONValue&) {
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

  ok = Features(map, "max_afmeting", [&](wxJSONValue& p, wxJSONValue&) {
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

  ok = Features(map, "vaarweg", [&](wxJSONValue& p, wxJSONValue&) {
    m_vaarwegen[Id(p["id"])] = Str(p["name"]);
  }, fout);
  if (!ok) return false;

  Features(map, "meldpunt", [&](wxJSONValue& p, wxJSONValue&) {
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
  Features(map, "vts_centrale", [&](wxJSONValue& p, wxJSONValue&) {
    posten[Id(p["id"])] = {Str(p["name"]), Str(p["telephonenumber"])};
  }, nullptr);
  Features(map, "vts_sector", [&](wxJSONValue& p, wxJSONValue& g) {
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
                   {m.hoogte, s.hoogte, "hoogte"}};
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
      const Opening* beste = nullptr;
      bool beste_open = false, beste_onbekend = false, beste_krap = false;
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
        bool past_dicht = h >= 0 && h >= s.hoogte;
        bool krap = past_dicht && h < s.hoogte + s.marge_hoogte;
        if (vast && !past_dicht && h >= 0) continue;
        bool moet_open = !vast && !past_dicht;
        if (!beste || (beste_open && !moet_open)) {
          beste = &o;
          beste_open = moet_open;
          beste_onbekend = h < 0;
          beste_krap = krap;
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
        p.status = beste_open ? Punt::MOET_OPEN
                   : beste_onbekend ? Punt::ONBEKEND
                   : beste_krap ? Punt::KRAP
                                : Punt::VRIJ;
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
                                      const wxArrayString& via_vaarweg, int n,
                                      bool filter) const {
  // beoordeling van alle vakken voor dit schip
  std::unordered_map<long, std::pair<bool, std::vector<Punt>>> oordeel;
  std::unordered_map<long, double> extra;
  std::set<long> toegestaan;
  for (const auto& kv : m_vak) {
    auto& o = oordeel[kv.first];
    Beoordeel(kv.second, s, &o.first, &o.second);
    int open = 0;
    for (const auto& p : o.second)
      if (p.status == Punt::MOET_OPEN) open++;
    // elke brug die open moet telt als 1 km extra: een vrije doorvaart wint
    if (open) extra[kv.first] = 1.0 * open;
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
      const LL& ku = m_knoop.count(u) ? m_knoop.at(u) : c.front();
      if (Haversine(c.front(), ku) > Haversine(c.back(), ku)) std::reverse(c.begin(), c.end());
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
  if (!p.type.IsEmpty()) voeg("Type", TypeNaam(p.type));
  if (p.hoogte >= 0 && std::fabs(p.hoogte - 2.92) > 1e-6)
    voeg(p.type == "VST" ? "Doorvaarthoogte" : "Doorvaarthoogte gesloten", G(p.hoogte) + " m");
  if (p.breedte >= 0) voeg("Doorvaartbreedte", G(p.breedte) + " m");
  if (p.soort == Punt::BRUG && p.openingen.size() > 1) {
    wxString t;
    for (const Opening* op : p.openingen) {
      if (op->hoogte < 0 || op->breedte < 0) continue;
      if (!t.IsEmpty()) t += "; ";
      t += TypeNaam(op->type) + ", h " + G(op->hoogte) + " m, b " + G(op->breedte) + " m";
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

Reis Netwerk::Plan(const LL& van, const LL& naar, const Schip& s, const std::vector<LL>& via,
                   const wxArrayString& via_vaarweg, const wxString& start,
                   const wxString& eind) const {
  Reis reis;
  reis.start = start;
  reis.eind = eind;
  reis.gemaakt = wxDateTime::Now().FormatISOCombined();
  const wxString maal = U(" × ");
  reis.schip = Getal(s.lengte, 2) + maal + Getal(s.breedte, 2) + maal + Getal(s.hoogte, 2) + " m";

  std::vector<Gevonden> alle = Routes(van, naar, s, via, via_vaarweg, 3, true);
  // kortste route zonder scheepsfilter: tonen als die korter is maar niet kan
  auto kort = Routes(van, naar, s, via, via_vaarweg, 1, false);
  double beste = 1e18;
  for (const auto& g : alle) beste = std::min(beste, g.km);
  if (!kort.empty() && kort[0].km < beste - 1.0) alle.push_back(kort[0]);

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

    int redenen = 0, meer = 0;
    std::set<std::pair<wxString, long>> gezien;
    for (const auto& [p, km] : g.punten) {
      if (p.soort == Punt::TRAJECT && p.status != Punt::BLOKKEERT) continue;
      if (!gezien.insert({p.naam, std::lround(km * 10)}).second) continue;  // dubbelen
      Object o;
      o.km = km;
      o.naam = p.naam;
      o.soort = p.soort == Punt::SLUIS ? "sluis" : p.soort == Punt::BRUG ? "brug" : "traject";
      static const char* ST[] = {"vrij", "open", "krap", "onbekend", "blokkeert"};
      o.status = ST[p.status];
      o.hoogte = std::fabs(p.hoogte - 2.92) < 1e-6 ? -1 : p.hoogte;
      o.lat = p.xy.lat;
      o.lon = p.xy.lon;
      if (p.object) {
        auto kan = m_vhf.find(p.object->id);
        if (kan != m_vhf.end()) o.vhf = kan->second;
      }
      if (p.status == Punt::BLOKKEERT) {
        o.laag = 1;
        if (p.soort == Punt::BRUG) {
          wxString d;
          if (p.hoogte >= 0 && p.hoogte < s.hoogte + s.marge_hoogte)
            d = "doorvaarthoogte " + G(p.hoogte) + " m, nodig " + G(s.hoogte + s.marge_hoogte) + " m";
          if (p.breedte >= 0 && p.breedte < s.breedte + s.marge_breedte)
            d += (d.IsEmpty() ? "" : ", ") + wxString("breedte ") + G(p.breedte) + " m, nodig " +
                 G(s.breedte + s.marge_breedte) + " m";
          o.melding = d.IsEmpty() ? wxString("geen passende doorvaartopening") : d;
        } else if (p.soort == Punt::SLUIS) {
          o.melding = p.reden.IsEmpty() ? U("geen sluiskolk groot genoeg voor ") + G(s.lengte) +
                                              U(" × ") + G(s.breedte) + " m"
                                        : p.reden;
        } else {
          o.melding = "te klein voor dit schip";
        }
        if (redenen < 3)
          r.redenen.Add(o.naam + ": " + o.melding);
        else
          meer++;
        redenen++;
      } else if (p.status == Punt::KRAP) {
        o.laag = 2;
        o.melding = "krap: " + G(p.hoogte) + " m bij " + G(s.hoogte) + " m hoogte";
      } else if (p.status == Punt::ONBEKEND && p.soort == Punt::BRUG) {
        o.laag = 2;
        o.melding = "doorvaarthoogte onbekend";
      }
      ObjectKaart(p, &o);
      r.objecten.push_back(o);
    }
    if (meer) r.redenen.Add(wxString::Format("en nog %d andere", meer));
    // objecten op dezelfde (vereenvoudigde) lijn projecteren als de scheepspositie
    for (auto& o : r.objecten) {
      double d = 0, k = r.KmLangsRoute(o.lat, o.lon, &d);
      if (d < 0.3) o.km = k;
    }
    std::stable_sort(r.objecten.begin(), r.objecten.end(),
                     [](const Object& a, const Object& b) { return a.km < b.km; });
    reis.routes.push_back(r);
  }
  std::stable_sort(reis.routes.begin(), reis.routes.end(), [](const Route& a, const Route& b) {
    if (a.Mogelijk() != b.Mogelijk()) return a.Mogelijk();
    return a.km < b.km;
  });
  return reis;
}
