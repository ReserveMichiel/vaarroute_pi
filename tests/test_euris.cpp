// Test: het buitenlandse net (EuRIS, omgezet door tools/euris_omzetten.py)
// naast het Nederlandse net inlezen, aan de grens aansluiten en plannen.
//
//   NL: 1 ──── 2 |grens| E1 ── 'Pont fixe' (hoogte onbekend, klasse I) + 'Pont levant' ── E2
//                                                                                      /  \
//                                    E2 ── 'Pont inconnu' (hoogte onbekend, geen klasse) ── E3
//                                    E2 ── E4 ── E3 (omweg, Wallonië: geen gegevens over kunstwerken)
//
// Afspraken (december 2026): hoogte onbekend op een vaarweg van spitsmaat of
// groter = let op ("meestal 3,50 m of meer"); hoogte onbekend zonder klasse =
// rode vlag en liever vermijden; een stuk waar EuRIS geen kunstwerken kent =
// rode melding "geen gegevens… vooraf navragen"; beweegbare brug zonder
// bedieningstijden = let op.
#include <cstdio>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/init.h>

#include "netwerk.h"

namespace {
int fouten = 0;
void Controleer(bool goed, const wxString& wat) {
  printf("%s %s\n", goed ? "goed " : "FOUT ", (const char*)wat.utf8_str());
  if (!goed) fouten++;
}
void Controleer(bool goed, const char* wat) { Controleer(goed, wxString::FromUTF8(wat)); }

void Schrijf(const wxString& map, const char* laag, const wxString& features) {
  wxFFile f(map + "/" + laag + ".0.json", "w");
  f.Write("{\"type\":\"FeatureCollection\",\"features\":[" + features + "]}");
}
wxString Knoop(long id, double x, double y) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%g,%g]},\"properties\":{\"id\":%ld}}",
      x, y, id);
}
wxString JVak(long id, long a, long b, double x1, double y1, double x2, double y2,
             const char* extra = "") {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[%g,%g],[%g,%g]]},"
      "\"properties\":{\"id\":%ld,\"fairwayid\":%ld,\"startjunctionid\":%ld,\"endjunctionid\":%ld,"
      "\"routeid\":%ld,\"routekmbegin\":0,\"routekmend\":10%s}}",
      x1, y1, x2, y2, id, id, a, b, id, extra);
}
wxString JObject(long id, const char* naam, double x, double y, long vak) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%g,%g]},"
      "\"properties\":{\"id\":%ld,\"name\":\"%s\",\"fairwaysectionid\":%ld}}",
      x, y, id, naam, vak);
}
wxString JOpening(long id, long ouder, double x, double y, long vak, const char* type, const char* hoogte) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%g,%g]},"
      "\"properties\":{\"id\":%ld,\"parentid\":%ld,\"fairwaysectionid\":%ld,\"type\":\"%s\","
      "\"parentgeotype\":\"bridge\",\"clearanceheightclosed\":%s,\"width\":null}}",
      x, y, id, ouder, vak, type, hoogte);
}
wxString NieuweMap() {
  wxString m = wxFileName::CreateTempFileName("net");
  wxRemoveFile(m);
  wxFileName::Mkdir(m, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  return m;
}

const long E = EURIS_ID0;

const ::Object* Zoek(const Route& r, const wxString& naam) {
  for (const auto& o : r.objecten)
    if (o.naam.Contains(naam)) return &o;
  return nullptr;
}
}  // namespace

int main() {
  wxInitializer init;
  // Nederland
  wxString nl = NieuweMap();
  Schrijf(nl, "vaarwegjunctie", Knoop(1, 5.00, 51.00) + "," + Knoop(2, 5.10, 51.00));
  Schrijf(nl, "vaarwegvak", JVak(10, 1, 2, 5.00, 51.00, 5.10, 51.00));
  for (const char* leeg : {"brug", "sluis", "opening", "sluiskolk", "max_afmeting", "vaarweg", "isrs"})
    Schrijf(nl, leeg, "");

  // buitenland, zoals het omzetscript het schrijft
  wxString eu = NieuweMap();
  Schrijf(eu, "vaarwegjunctie",
          Knoop(E + 1, 5.1005, 51.00) + "," + Knoop(E + 2, 5.20, 51.00) + "," + Knoop(E + 3, 5.30, 51.00) +
              "," + Knoop(E + 4, 5.25, 51.03));
  Schrijf(eu, "vaarwegvak",
          JVak(E + 110, E + 1, E + 2, 5.1005, 51.00, 5.20, 51.00, ",\"cemt\":\"I\",\"bron\":\"EuRIS\"") + "," +
              JVak(E + 111, E + 2, E + 3, 5.20, 51.00, 5.30, 51.00, ",\"cemt\":null,\"bron\":\"EuRIS\"") + "," +
              JVak(E + 112, E + 2, E + 4, 5.20, 51.00, 5.25, 51.03,
                  ",\"cemt\":\"IV\",\"bron\":\"EuRIS\",\"zonder_objecten\":true") + "," +
              JVak(E + 113, E + 4, E + 3, 5.25, 51.03, 5.30, 51.00,
                  ",\"cemt\":\"IV\",\"bron\":\"EuRIS\",\"zonder_objecten\":true"));
  Schrijf(eu, "brug",
          JObject(E + 300, "Pont fixe", 5.13, 51.00, E + 110) + "," +
              JObject(E + 301, "Pont levant", 5.16, 51.00, E + 110) + "," +
              JObject(E + 302, "Pont inconnu", 5.25, 51.00, E + 111));
  Schrijf(eu, "opening",
          JOpening(E + 400, E + 300, 5.13, 51.00, E + 110, "VST", "null") + "," +
              JOpening(E + 401, E + 301, 5.16, 51.00, E + 110, "HEF", "null") + "," +
              JOpening(E + 402, E + 302, 5.25, 51.00, E + 111, "VST", "null"));
  Schrijf(eu, "vaarweg",
          wxString::Format("{\"properties\":{\"id\":%ld,\"name\":\"Meuse\"}}", E + 112) + "," +
              wxString::Format("{\"properties\":{\"id\":%ld,\"name\":\"Meuse\"}}", E + 113));
  for (const char* leeg : {"sluis", "sluiskolk", "max_afmeting", "isrs"}) Schrijf(eu, leeg, "");

  Schip s;
  s.kruiphoogte = 3.30;
  wxArrayString geen;
  wxString fout;

  Netwerk alleen_nl;
  Controleer(alleen_nl.Laad(nl, &fout), "alleen Nederland ingelezen");
  Controleer(alleen_nl.Grensaansluitingen() == 0, "zonder buitenland geen grensaansluitingen");

  Netwerk net;
  Controleer(net.Laad(nl, &fout, eu), "Nederland + buitenland ingelezen " + fout);
  Controleer(net.Grensaansluitingen() == 1,
             wxString::Format("een grensaansluiting (los eind NL en los eind EuRIS, 35 m): %d",
                              net.Grensaansluitingen()));

  Reis r = net.Plan(LL{5.00, 51.00}, LL{5.30, 51.00}, s, {}, geen, "2027-05-10", "2027-05-10");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "route van Nederland naar het buitenland");
  if (!r.routes.empty()) {
    const Route& a = r.routes[0];
    Controleer(a.km > 20 && a.km < 30, wxString::Format("route A over de grens: %.1f km", a.km));
    const ::Object* f = Zoek(a, "Pont fixe");
    Controleer(f && f->laag == 2 && f->melding.Contains("spitsmaat"),
               "hoogte onbekend op klasse I: let op, 'spitsmaat' (" + (f ? f->melding : wxString()) + ")");
    const ::Object* l = Zoek(a, "Pont levant");
    Controleer(l && l->laag == 2 && l->melding.Contains("bedieningstijden onbekend"),
               "beweegbare brug zonder tijden: let op (" + (l ? l->melding : wxString()) + ")");
    Controleer(!Zoek(a, "Pont inconnu"), "brug zonder hoogte én zonder klasse wordt vermeden");
    const ::Object* m = Zoek(a, "Meuse");
    Controleer(m && m->laag == 1 && m->melding.Contains("geen gegevens over bruggen en sluizen"),
               "stuk zonder kunstwerken in EuRIS: rode melding (" + (m ? m->melding : wxString()) + ")");
    bool een_keer = 0;
    int n = 0;
    for (const auto& o : a.objecten) n += o.melding.Contains("geen gegevens over bruggen") ? 1 : 0;
    een_keer = n == 1;
    Controleer(een_keer, wxString::Format("die melding een keer voor het hele stuk (%d)", n));
  }
  // zonder omweg: de route gaat dan wel langs de onbekende brug, als rode vlag
  Schrijf(eu, "vaarwegvak",
          JVak(E + 110, E + 1, E + 2, 5.1005, 51.00, 5.20, 51.00, ",\"cemt\":\"I\",\"bron\":\"EuRIS\"") + "," +
              JVak(E + 111, E + 2, E + 3, 5.20, 51.00, 5.30, 51.00, ",\"cemt\":null,\"bron\":\"EuRIS\""));
  Netwerk zonder_omweg;
  zonder_omweg.Laad(nl, &fout, eu);
  r = zonder_omweg.Plan(LL{5.00, 51.00}, LL{5.30, 51.00}, s, {}, geen, "2027-05-10", "2027-05-10");
  const ::Object* p = r.routes.empty() ? nullptr : Zoek(r.routes[0], "Pont inconnu");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "zonder omweg: route blijft mogelijk");
  Controleer(p && p->laag == 1 && p->melding.Contains("vooraf navragen"),
             "onbekende brug zonder klasse is een rode vlag");

  wxFileName::Rmdir(nl, wxPATH_RMDIR_RECURSIVE);
  wxFileName::Rmdir(eu, wxPATH_RMDIR_RECURSIVE);
  printf(fouten ? "\n%d FOUT(EN)\n" : "\nalles goed\n", fouten);
  return fouten ? 1 : 0;
}
