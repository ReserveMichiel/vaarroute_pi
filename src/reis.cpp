// Vaarroute plugin: inlezen van een reis (JSON uit de routeplanner).
// License: GPLv3+
#include "reis.h"

#include <algorithm>
#include <cmath>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/jsonreader.h>
#include <wx/jsonval.h>

namespace {

double Afstand(double lat1, double lon1, double lat2, double lon2) {
  const double r = 6371.0, d2r = M_PI / 180.0;
  double dlat = (lat2 - lat1) * d2r, dlon = (lon2 - lon1) * d2r;
  double a = std::sin(dlat / 2) * std::sin(dlat / 2) +
             std::cos(lat1 * d2r) * std::cos(lat2 * d2r) * std::sin(dlon / 2) *
                 std::sin(dlon / 2);
  return 2 * r * std::asin(std::min(1.0, std::sqrt(a)));
}

wxString Tekst(wxJSONValue v) {
  if (v.IsNull()) return "";
  if (v.IsString()) return v.AsString();
  if (v.IsDouble()) return Getal(v.AsDouble(), 2);
  if (v.IsInt()) return wxString::Format("%d", v.AsInt());
  return "";
}

double Getal(wxJSONValue v, double standaard) {
  if (v.IsDouble()) return v.AsDouble();
  if (v.IsInt()) return v.AsInt();
  if (v.IsLong()) return static_cast<double>(v.AsLong());
  return standaard;
}

wxArrayString Lijst(wxJSONValue v) {
  wxArrayString uit;
  for (int i = 0; i < v.Size(); i++) uit.Add(Tekst(v[i]));
  return uit;
}

bool LeesJson(const wxString& pad, wxJSONValue* uit, wxString* fout) {
  wxFFile f(pad, "rb");
  wxString inhoud;
  if (!f.IsOpened() || !f.ReadAll(&inhoud, wxConvUTF8)) {
    if (fout) *fout = "Kan bestand niet lezen: " + pad;
    return false;
  }
  wxJSONReader lezer;
  if (lezer.Parse(inhoud, uit) > 0) {
    if (fout) *fout = "Ongeldig bestand " + pad + ": " + lezer.GetErrors()[0];
    return false;
  }
  return true;
}

}  // namespace

wxString Getal(double v, int decimalen) {
  wxString s = wxString::Format("%.*f", decimalen, v);
  s.Replace(".", ",");
  return s;
}

wxString Object::Samenvatting() const {
  wxString s;
  if (soort == "sluis")
    s = "Sluis";
  else if (status == "open")
    s = "Moet open" + (hoogte >= 0 ? wxString::FromUTF8(" · dicht ") + Getal(hoogte, 2) + " m" : "");
  else if (status == "kruip")
    s = "";  // staat al in de melding
  else if (status == "krap")
    s = "Krap" + (hoogte >= 0 ? wxString::FromUTF8(" · ") + Getal(hoogte, 2) + " m" : "");
  else if (status == "onbekend")
    s = "Hoogte onbekend";
  else if (status == "blokkeert")
    s = "Te laag of te smal";
  else
    s = "Vrij" + (hoogte >= 0 ? wxString::FromUTF8(" · ") + Getal(hoogte, 2) + " m" : "");
  if (!vhf.IsEmpty())
    s += (s.IsEmpty() ? wxString("Marifoon ") : wxString::FromUTF8(" · marifoon ")) + wxJoin(vhf, '/');
  return s;
}

std::pair<double, double> Route::PuntOpKm(double km) const {
  if (lijn.empty()) return {0, 0};
  if (lijn_km.size() != lijn.size() || km <= lijn_km.front()) return lijn.front();
  for (size_t i = 1; i < lijn.size(); i++) {
    if (lijn_km[i] < km) continue;
    double d = lijn_km[i] - lijn_km[i - 1];
    double t = d > 0 ? (km - lijn_km[i - 1]) / d : 0;
    return {lijn[i - 1].first + t * (lijn[i].first - lijn[i - 1].first),
            lijn[i - 1].second + t * (lijn[i].second - lijn[i - 1].second)};
  }
  return lijn.back();
}

std::vector<std::pair<double, double>> Route::Stuk(double van_km, double tot_km) const {
  std::vector<std::pair<double, double>> uit;
  if (lijn.size() < 2 || lijn_km.size() != lijn.size() || tot_km <= van_km) return uit;
  uit.push_back(PuntOpKm(van_km));
  for (size_t i = 0; i < lijn.size(); i++)
    if (lijn_km[i] > van_km && lijn_km[i] < tot_km) uit.push_back(lijn[i]);
  uit.push_back(PuntOpKm(tot_km));
  return uit;
}

double Route::KmLangsRoute(double lat, double lon, double* afstand_lijn_km) const {
  double beste = 1e9, beste_km = 0;
  const double kx = 111.32 * std::cos(lat * M_PI / 180.0), ky = 110.57;
  for (size_t i = 0; i + 1 < lijn.size(); i++) {
    double ax = (lijn[i].second - lon) * kx, ay = (lijn[i].first - lat) * ky;
    double bx = (lijn[i + 1].second - lon) * kx, by = (lijn[i + 1].first - lat) * ky;
    double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? std::max(0.0, std::min(1.0, -(ax * dx + ay * dy) / l2)) : 0;
    double px = ax + t * dx, py = ay + t * dy, d = std::sqrt(px * px + py * py);
    if (d < beste) {
      beste = d;
      beste_km = lijn_km[i] + t * (lijn_km[i + 1] - lijn_km[i]);
    }
  }
  if (afstand_lijn_km) *afstand_lijn_km = beste;
  return beste_km;
}

bool Reis::Laad(const wxString& pad, wxString* fout) {
  wxJSONValue wortel;
  if (!LeesJson(pad, &wortel, fout)) return false;
  const wxString map = wxFileName(pad).GetPath();
  naam = Tekst(wortel["naam"]);
  start = Tekst(wortel["start"]);
  eind = Tekst(wortel["eind"]);
  gemaakt = Tekst(wortel["gemaakt"]);
  wxJSONValue s = wortel["schip"];
  const wxString maal = wxString::FromUTF8(" × ");
  schip = Getal(Getal(s["lengte"], 0), 2) + maal + Getal(Getal(s["breedte"], 0), 2) + maal +
          Getal(Getal(s["hoogte"], 0), 2) + " m";
  routes.clear();
  wxJSONValue rs = wortel["routes"];
  for (int i = 0; i < rs.Size(); i++) {
    wxJSONValue r = rs[i];
    if (r.HasMember("bestand")) {  // route in een eigen bestand
      wxFileName fn(map, r["bestand"].AsString());
      if (!LeesJson(fn.GetFullPath(), &r, fout)) return false;
    }
    Route route;
    route.km = Getal(r["km"], 0);
    route.status = Tekst(r["status"]);
    route.redenen = Lijst(r["redenen"]);
    route.vaarwegen = Lijst(r["vaarwegen"]);
    route.vrij_vanaf = Tekst(r["vrij_vanaf"]);
    for (int j = 0; j < r["marifoon"].Size(); j++) {
      wxJSONValue m = r["marifoon"][j];
      Sector sec;
      sec.naam = Tekst(m["naam"]);
      sec.kanaal = Tekst(m["kanaal"]);
      sec.post = Tekst(m["post"]);
      sec.telefoon = Tekst(m["telefoon"]);
      sec.van_km = Getal(m["van_km"], 0);
      sec.tot_km = Getal(m["tot_km"], 0);
      route.marifoon.push_back(sec);
    }
    for (int j = 0; j < r["objecten"].Size(); j++) {
      wxJSONValue o = r["objecten"][j];
      Object ob;
      ob.km = Getal(o["km"], 0);
      ob.naam = Tekst(o["naam"]);
      ob.soort = Tekst(o["soort"]);
      ob.status = Tekst(o["status"]);
      ob.hoogte = Getal(o["hoogte"], -1);
      ob.lat = Getal(o["lat"], 0);
      ob.lon = Getal(o["lon"], 0);
      ob.vhf = Lijst(o["vhf"]);
      ob.laag = static_cast<int>(Getal(o["laag"], 0));
      ob.melding = Tekst(o["melding"]);
      ob.wanneer = Lijst(o["wanneer"]);
      wxJSONValue k = o["kaart"];
      for (int n = 0; n < k.Size(); n++)
        ob.kaart.emplace_back(Tekst(k[n][0]), Tekst(k[n][1]));
      route.objecten.push_back(ob);
    }
    wxJSONValue l = r["lijn"];
    double totaal = 0;
    for (int j = 0; j < l.Size(); j++) {
      double la = Getal(l[j][0], 0), lo = Getal(l[j][1], 0);
      if (!route.lijn.empty())
        totaal += Afstand(route.lijn.back().first, route.lijn.back().second, la, lo);
      route.lijn.emplace_back(la, lo);
      route.lijn_km.push_back(totaal);
    }
    // schaal de lijn naar de officiele routelengte (lijn is vereenvoudigd)
    if (totaal > 0)
      for (auto& k : route.lijn_km) k *= route.km / totaal;
    // objecten op dezelfde lijn projecteren als de scheepspositie, zodat
    // 'gepasseerd' precies klopt
    for (auto& ob : route.objecten) {
      double d = 0, k = route.KmLangsRoute(ob.lat, ob.lon, &d);
      if (d < 0.3) ob.km = k;
    }
    std::stable_sort(route.objecten.begin(), route.objecten.end(),
                     [](const Object& a, const Object& b) { return a.km < b.km; });
    routes.push_back(route);
  }
  if (routes.empty()) {
    if (fout) *fout = "Geen routes in reisbestand.";
    return false;
  }
  return true;
}
