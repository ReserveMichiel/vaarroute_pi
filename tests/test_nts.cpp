// Test: scheepvaartberichten (NtS) lezen, beoordelen en bij de route zetten.
//
// Deel 1 leest echte berichten van vaarweginformatie.nl (nts_voorbeelden.xml,
// opgehaald 23-12-2026): tijdvakken, intrekkingen, 'minder diepte'.
// Deel 2 plant over een klein nagemaakt vaarwegnet met nagemaakte berichten:
//
//   S ── kort, met 'Korte sluis' (hele reis gestremd) ── M ── 'Draaibrug' + 'Hoge brug' ── E
//    \── langer: 'Grote sluis' (één kolk dicht), oponthoud 2 uur ── N ──/
//
// Afspraken (december 2026): gestremd voor de hele reis -> route valt af met
// uitleg; een deel van de reis -> actie met tijden; één kolk dicht of oponthoud
// -> let op (oponthoud telt mee in de vaartijd); 'geen bediening' telt alleen
// als de brug voor dit schip open moet; maten uit een bericht worden met het
// schip vergeleken; ingetrokken berichten tellen niet.
#include <cmath>
#include <cstdio>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/init.h>

#include "netwerk.h"
#include "nts.h"

namespace {
int fouten = 0;
void Controleer(bool goed, const wxString& wat) {
  printf("%s %s\n", goed ? "goed " : "FOUT ", (const char*)wat.utf8_str());
  if (!goed) fouten++;
}
void Controleer(bool goed, const char* wat) { Controleer(goed, wxString::FromUTF8(wat)); }

wxDateTime D(const char* iso) {
  wxDateTime d;
  d.ParseISODate(iso);
  return d;
}

const NtsBericht* Nummer(const NtsBerichten& b, const wxString& nr) {
  for (const auto& x : b.Alle())
    if (x.nummer == nr) return &x;
  return nullptr;
}

const NtsBeperking* Code(const NtsBericht* b, const wxString& code) {
  if (!b) return nullptr;
  for (const auto& o : b->objecten)
    for (const auto& l : o.beperkingen)
      if (l.code == code) return &l;
  return nullptr;
}

// --- nagemaakt vaarwegnet -------------------------------------------------

void Schrijf(const wxString& map, const char* laag, const wxString& features) {
  wxFFile f(map + "/" + laag + ".0.json", "w");
  f.Write("{\"type\":\"FeatureCollection\",\"features\":[" + features + "]}");
}

wxString Vak(long id, long a, long b, double x1, double y1, double x2, double y2) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[%g,%g],[%g,%g],[%g,%g]]},"
      "\"properties\":{\"id\":%ld,\"fairwayid\":%ld,\"startjunctionid\":%ld,\"endjunctionid\":%ld,"
      "\"routeid\":%ld,\"routekmbegin\":0,\"routekmend\":10}}",
      x1, y1, (x1 + x2) / 2, (y1 + y2) / 2, x2, y2, id, id, a, b, id);
}
wxString Knoop(long id, double x, double y) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%g,%g]},"
      "\"properties\":{\"id\":%ld}}",
      x, y, id);
}
wxString Punt(const char* laag_naam, long id, double x, double y, long vak, long isrs) {
  return wxString::Format(
      "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%g,%g]},"
      "\"properties\":{\"id\":%ld,\"name\":\"%s\",\"fairwaysectionid\":%ld,\"isrsid\":%ld}}",
      x, y, id, laag_naam, vak, isrs);
}
wxString Isrs(long id, const char* code) {
  return wxString::Format("{\"properties\":{\"id\":%ld,\"code\":\"%s\"}}", id, code);
}

wxString MaakNet() {
  wxString map = wxFileName::CreateTempFileName("net");
  wxRemoveFile(map);
  wxFileName::Mkdir(map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  Schrijf(map, "vaarwegjunctie",
          Knoop(1, 5.00, 52.00) + "," + Knoop(2, 5.10, 52.00) + "," + Knoop(3, 5.05, 52.06) + "," +
              Knoop(4, 5.20, 52.00));
  Schrijf(map, "vaarwegvak",
          Vak(10, 1, 2, 5.00, 52.00, 5.10, 52.00) + "," + Vak(11, 1, 3, 5.00, 52.00, 5.05, 52.06) +
              "," + Vak(12, 3, 2, 5.05, 52.06, 5.10, 52.00) + "," +
              Vak(13, 2, 4, 5.10, 52.00, 5.20, 52.00));
  Schrijf(map, "sluis",
          Punt("Korte sluis", 100, 5.05, 52.00, 10, 900) + "," +
              Punt("Grote sluis", 110, 5.075, 52.03, 12, 910));
  Schrijf(map, "sluiskolk",
          "{\"properties\":{\"id\":101,\"parentid\":100,\"fairwaysectionid\":10,\"length\":120,"
          "\"width\":12,\"isrsid\":901}},"
          "{\"properties\":{\"id\":111,\"parentid\":110,\"fairwaysectionid\":12,\"length\":120,"
          "\"width\":12,\"isrsid\":911}},"
          "{\"properties\":{\"id\":112,\"parentid\":110,\"fairwaysectionid\":12,\"length\":120,"
          "\"width\":12,\"isrsid\":912}}");
  Schrijf(map, "brug",
          Punt("Draaibrug", 200, 5.13, 52.00, 13, 920).Left(Punt("Draaibrug", 200, 5.13, 52.00, 13, 920).length() - 2) +
              ",\"operatingtimesid\":500}}," +
              Punt("Hoge brug", 210, 5.17, 52.00, 13, 930));
  Schrijf(map, "opening",
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.13,52.00]},"
          "\"properties\":{\"id\":300,\"parentid\":200,\"fairwaysectionid\":13,\"name\":\"Draaibrug\","
          "\"type\":\"BEW\",\"parentgeotype\":\"bridge\",\"clearanceheightclosed\":1.0,\"width\":12,"
          "\"isrsid\":921}},"
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.17,52.00]},"
          "\"properties\":{\"id\":310,\"parentid\":210,\"fairwaysectionid\":13,\"name\":\"Hoge brug\","
          "\"type\":\"VST\",\"parentgeotype\":\"bridge\",\"clearanceheightclosed\":9.0,\"width\":30,"
          "\"isrsid\":931}}");
  Schrijf(map, "isrs",
          Isrs(900, "NLTST00000SLUISK0001") + "," + Isrs(901, "NLTST00000SLUISK0002") + "," +
              Isrs(910, "NLTST00000SLUISG0001") + "," + Isrs(911, "NLTST00000SLUISG0002") + "," +
              Isrs(912, "NLTST00000SLUISG0003") + "," + Isrs(920, "NLTST00000DRAAIB0001") + "," +
              Isrs(921, "NLTST00000DRAAIB0002") + "," + Isrs(930, "NLTST00000HOOGBR0001") + "," +
              Isrs(931, "NLTST00000HOOGBR0002"));
  for (const char* leeg : {"max_afmeting", "vaarweg", "meldpunt", "vts_centrale", "vts_sector"})
    Schrijf(map, leeg, "");
  // Draaibrug: maandag t/m zaterdag 09:00-17:00, zondag geen bediening
  {
    const double NUL = 946681200000.0;
    wxFFile f(map + "/bediening.0.json", "w");
    f.Write(wxString::Format(
        "{\"Result\":[{\"Id\":500,\"Name\":\"Draaibrug\",\"OperatingPeriods\":[{\"Start\":\"0101\","
        "\"End\":\"1231\",\"OperatingRules\":[{\"From\":%.0f,\"To\":%.0f,\"IsMonday\":true,"
        "\"IsTuesday\":true,\"IsWednesday\":true,\"IsThursday\":true,\"IsFriday\":true,"
        "\"IsSaturday\":true,\"IsSunday\":false}]}]}]}",
        NUL + 9 * 3600000.0, NUL + 17 * 3600000.0));
  }
  return map;
}

// --- nagemaakte berichten, in de vorm van de dienst -----------------------

wxString Periode(const char* van, const char* tot, const char* t1 = nullptr,
                 const char* t2 = nullptr, const char* interval = nullptr) {
  wxString s = "<ns2:limitation_period><ns2:date_start>" + wxString(van) + "+01:00</ns2:date_start>";
  if (tot) s += "<ns2:date_end>" + wxString(tot) + "+01:00</ns2:date_end>";
  if (t1) s += "<ns2:time_start>" + wxString(t1) + ":00</ns2:time_start>";
  if (t2) s += "<ns2:time_end>" + wxString(t2) + ":00</ns2:time_end>";
  if (interval) s += "<ns2:interval_code>" + wxString(interval) + "</ns2:interval_code>";
  return s + "</ns2:limitation_period>";
}
wxString Beperking(const char* code, const wxString& perioden, const char* waarde = nullptr,
                   const char* eenheid = nullptr) {
  wxString s = "<ns2:limitation>" + perioden + "<ns2:limitation_code>" + code + "</ns2:limitation_code>";
  if (waarde) s += "<ns2:value>" + wxString(waarde) + "</ns2:value>";
  if (eenheid) s += "<ns2:unit>" + wxString(eenheid) + "</ns2:unit>";
  return s + "</ns2:limitation>";
}
wxString NtsObj(const char* isrs, const char* naam, const char* soort, const wxString& beperkingen) {
  return "<ns2:object><ns2:geo_object><ns2:id>" + wxString(isrs) + "</ns2:id><ns2:name>" + naam +
         "</ns2:name><ns2:type_code>" + soort + "</ns2:type_code></ns2:geo_object>" + beperkingen +
         "</ns2:object>";
}
wxString Traject(const char* naam, double lat, double lon, const wxString& beperkingen) {
  auto graden = [](double v, char h) {
    int g = (int)v;
    return wxString::Format("%03d %.4f %c", g, (v - g) * 60, h);
  };
  return "<ns2:fairway_section><ns2:geo_object><ns2:id>NLTST00000FWY0000001</ns2:id><ns2:name>" +
         wxString(naam) + "</ns2:name><ns2:type_code>FWY</ns2:type_code><ns2:coordinate><ns2:lat>" +
         graden(lat, 'N') + "</ns2:lat><ns2:long>" + graden(lon, 'E') +
         "</ns2:long></ns2:coordinate><ns2:fairway_name>Testvaart</ns2:fairway_name></ns2:geo_object>" +
         beperkingen + "</ns2:fairway_section>";
}
wxString Bericht(int nummer, int volg, const char* onderwerp, const wxString& objecten,
                 const char* geldig_van = "2027-01-01", bool met_eind = true) {
  return wxString::Format(
             "<result_message><ns2:ftm><ns2:nts_number><ns2:organisation>Test</ns2:organisation>"
             "<ns2:year>2027</ns2:year><ns2:number>%d</ns2:number><ns2:serial_number>%d</ns2:serial_number>"
             "</ns2:nts_number><ns2:subject_code>%s</ns2:subject_code>",
             nummer, volg, onderwerp) +
         "<ns2:validity_period><ns2:date_start>" + wxString(geldig_van) + "+01:00</ns2:date_start>" +
         (met_eind ? wxString("<ns2:date_end>2027-01-31+01:00</ns2:date_end>") : wxString()) +
         "</ns2:validity_period>"
         "<ns2:contents>Testbericht.</ns2:contents><ns2:source>test</ns2:source>" +
         objecten + "</ns2:ftm></result_message>";
}
wxString Antwoord(const wxString& berichten) {
  return "<?xml version='1.0' encoding='UTF-8'?><S:Envelope "
         "xmlns:S=\"http://schemas.xmlsoap.org/soap/envelope/\"><S:Body><get_messages_result "
         "xmlns=\"http://www.ris.eu/nts.ms/2.0.4.0\" xmlns:ns2=\"http://www.ris.eu/nts/4.0.4.0\">" +
         berichten + "</get_messages_result></S:Body></S:Envelope>";
}

const ::Object* Zoek(const Route& r, const wxString& naam) {
  for (const auto& o : r.objecten)
    if (o.naam == naam) return &o;
  return nullptr;
}
bool Bevat(const wxArrayString& a, const wxString& t) {
  for (const auto& x : a)
    if (x.Contains(t)) return true;
  return false;
}
}  // namespace

int main(int argc, char** argv) {
  wxInitializer init;
  wxString hier = wxFileName(argv[0]).GetPath();
  if (hier.IsEmpty()) hier = ".";

  // ---- deel 1: echte berichten ----
  NtsBerichten echt;
  wxFFile f(hier + "/nts_voorbeelden.xml", "rb");
  wxString xml;
  Controleer(f.IsOpened() && f.ReadAll(&xml, wxConvUTF8), "nts_voorbeelden.xml gelezen");
  Controleer(echt.LeesXml(xml) == 6, "zes echte berichten in het antwoord");
  echt.Opschonen();
  Controleer(echt.Alle().size() == 5 && !Nummer(echt, "2026/7916"),
             "intrekking (2026/7916, CANCEL) weggelaten");

  const NtsBeperking* hen = Code(Nummer(echt, "2026/7878"), "OBSTRU");
  Controleer(hen != nullptr, "Henriettesluis: stremming gelezen");
  if (hen) {
    Controleer(NtsDekking(*hen, D("2026-12-25"), D("2026-12-26")) == 2, "Henriettesluis 25-26 dec: hele reis dicht");
    Controleer(NtsDekking(*hen, D("2026-12-24"), D("2026-12-26")) == 1, "Henriettesluis 24-26 dec: een deel");
    Controleer(NtsDekking(*hen, D("2026-12-28"), D("2026-12-29")) == 0, "Henriettesluis 28-29 dec: open");
    Controleer(NtsWanneer(*hen).Contains("25 dec"), "Henriettesluis: wanneer = " + NtsWanneer(*hen));
  }
  const NtsBeperking* kon = Code(Nummer(echt, "2026/7122"), "OBSTRU");
  if (kon) {
    // zonder interval: doorlopend van 31 dec 's avonds tot 1 jan 's nachts
    Controleer(NtsDekking(*kon, D("2026-12-31"), D("2027-01-01")) == 1, "Koningshaven oudjaar: een deel van de reis");
    Controleer(NtsWanneer(*kon).Contains("31 dec") && !NtsWanneer(*kon).Contains("dagelijks"),
               "Koningshaven: doorlopend, niet 'dagelijks' (" + NtsWanneer(*kon) + ")");
  } else {
    Controleer(false, "Koningshaven: stremming gelezen");
  }
  const NtsBeperking* diep = Code(Nummer(echt, "2024/6765"), "AVADEP");
  Controleer(diep && diep->indicatie == "RED" && std::fabs(diep->waarde - 30) < 0.01,
             "Bergsche Maas: 30 cm minder diepte (RED), geen absolute diepte");
  const NtsBeperking* botlek = Code(Nummer(echt, "2026/7876"), "NOSERV");
  if (botlek) {
    Controleer(NtsDekking(*botlek, D("2027-01-09"), D("2027-01-10")) == 0, "Botlekbrug: weekend wel bediening");
    Controleer(NtsDekking(*botlek, D("2027-01-04"), D("2027-01-04")) == 1, "Botlekbrug: maandag overdag niet");
  } else {
    Controleer(false, "Botlekbrug: 'geen bediening' gelezen");
  }

  // ---- deel 2: plannen met berichten ----
  wxString map = MaakNet();
  Netwerk net;
  wxString fout;
  Controleer(net.Laad(map, &fout), "nagemaakt vaarwegnet ingelezen " + fout);
  Schip s;
  s.kruiphoogte = 3.30;
  wxArrayString geen;

  // zonder berichten: de korte weg door 'Korte sluis'
  Reis r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-10", "2027-01-11");
  Controleer(!r.routes.empty() && Zoek(r.routes[0], "Korte sluis"), "zonder berichten: door de korte sluis");

  NtsBerichten nts;
  wxString b =
      // Korte sluis: de hele maand dicht
      Bericht(1, 0, "ANNOUN",
              NtsObj("NLTST00000SLUISK0001", "Korte sluis", "LCK",
                     Beperking("OBSTRU", Periode("2027-01-01", "2027-01-31", nullptr, nullptr, "CON")))) +
      // Grote sluis: één kolk dicht, en oponthoud 2 uur
      Bericht(2, 0, "ANNOUN",
              NtsObj("NLTST00000SLUISG0003", "Grote sluis, oostkolk", "LKB",
                     Beperking("OBSTRU", Periode("2027-01-01", "2027-01-31")))) +
      Bericht(3, 0, "WARNIN",
              NtsObj("NLTST00000SLUISG0001", "Grote sluis", "LCK",
                     Beperking("DELAY", Periode("2027-01-01", "2027-01-31"), "2", "h"))) +
      // Draaibrug: 10 jan overdag geen bediening (moet open: actie, een deel)
      Bericht(4, 0, "ANNOUN",
              NtsObj("NLTST00000DRAAIB0001", "Draaibrug", "BRI",
                     Beperking("NOSERV", Periode("2027-01-10", "2027-01-10", "08:00", "12:00")))) +
      // Hoge brug: de hele maand geen bediening, maar hij hoeft niet open
      Bericht(5, 0, "ANNOUN",
              NtsObj("NLTST00000HOOGBR0001", "Hoge brug", "BRI",
                     Beperking("NOSERV", Periode("2027-01-01", "2027-01-31", nullptr, nullptr, "CON")) +
                         // ruime doorvaarthoogte: alleen informatie
                         Beperking("CLEHEI", Periode("2027-01-01", "2027-01-31"), "600", "cm") +
                         // 11 jan smaller (3,5 m < 4,25 m) -> actie, een deel
                         Beperking("VESBRE", Periode("2027-01-11", "2027-01-11"), "3.5", "m"))) +
      // ingetrokken: zou de draaibrug de hele maand dichtzetten
      Bericht(6, 0, "ANNOUN",
              NtsObj("NLTST00000DRAAIB0001", "Draaibrug", "BRI",
                     Beperking("OBSTRU", Periode("2027-01-01", "2027-01-31", nullptr, nullptr, "CON")))) +
      Bericht(6, 1, "CANCEL", "");
  nts.LeesXml(Antwoord(b));
  nts.Opschonen();
  Controleer(nts.Alle().size() == 5, wxString::Format("vijf geldige nagemaakte berichten (%zu)", nts.Alle().size()));
  net.ZetBerichten(&nts);

  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-10", "2027-01-11");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(),
             "met berichten: nog steeds een route" +
                 (r.routes.empty() ? wxString() : " (" + r.routes[0].status + ")"));
  if (!r.routes.empty()) {
    const Route& ro = r.routes[0];
    Controleer(!Zoek(ro, "Korte sluis"), "gestremde korte sluis wordt vermeden");
    Controleer(Bevat(r.afgevallen, "Korte sluis") && Bevat(r.afgevallen, "valt af"),
               "uitleg: een route valt af door de stremming van de korte sluis");
    const ::Object* g = Zoek(ro, "Grote sluis");
    Controleer(g && g->laag == 2 && g->NtsErnst() == 1, "één kolk dicht + oponthoud: let op");
    Controleer(std::fabs(ro.oponthoud_uur - 2) < 0.01, wxString::Format("oponthoud 2 uur in de vaartijd (%.1f)", ro.oponthoud_uur));
    const ::Object* d = Zoek(ro, "Draaibrug");
    Controleer(d && d->laag == 1 && d->NtsErnst() == 2, "draaibrug moet open, deel van de reis geen bediening: actie");
    Controleer(d && d->melding.Contains("Geen bediening") && d->melding.Contains("10 jan"),
               "melding met tijden: " + (d ? d->melding : wxString()));
    Controleer(ro.stremmingen >= 1, wxString::Format("route telt stremmingen (%d)", ro.stremmingen));
    bool ingetrokken = false;
    if (d)
      for (const auto& n : d->nts) ingetrokken |= n.nummer == "2027/6";
    Controleer(!ingetrokken, "ingetrokken bericht staat er niet bij");
    const ::Object* h = Zoek(ro, "Hoge brug");
    bool noserv_actie = false, clehei_info = false, vesbre_actie = false;
    if (h)
      for (const auto& n : h->nts) {
        if (n.tekst.StartsWith("Geen bediening")) noserv_actie = n.ernst >= 2;
        if (n.tekst.StartsWith("Doorvaarthoogte")) clehei_info = n.ernst == 0;
        if (n.tekst.StartsWith("Max. scheepsbreedte")) vesbre_actie = n.ernst == 2;
      }
    Controleer(h && !noserv_actie, "hoge brug hoeft niet open: 'geen bediening' is geen actie");
    Controleer(clehei_info, "doorvaarthoogte 6 m past ruim: alleen informatie");
    Controleer(vesbre_actie, "max. breedte 3,5 m < 4,25 m op 11 jan: actie");
  }

  // hele reis dicht én geen andere weg: wel een route, met de stremming als reden
  NtsBerichten dicht;
  dicht.LeesXml(Antwoord(Bericht(7, 0, "ANNOUN",
                                 NtsObj("NLTST00000HOOGBR0002", "Hoge brug", "BRI",
                                        Beperking("CLEHEI", Periode("2027-01-01", "2027-01-31"), "250", "cm")))));
  net.ZetBerichten(&dicht);
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-10", "2027-01-11");
  Controleer(r.routes.size() == 1 && !r.routes[0].Mogelijk(), "doorvaarthoogte 2,50 m de hele reis: niet mogelijk");
  if (!r.routes.empty()) {
    Controleer(Bevat(r.routes[0].redenen, "Hoge brug"), "reden: de hoge brug (bericht)");
    const ::Object* h = Zoek(r.routes[0], "Hoge brug");
    Controleer(h && h->laag == 1 && h->melding.Contains("2027/7"), "melding noemt het bericht: " + (h ? h->melding : wxString()));
  }
  net.ZetBerichten(nullptr);

  // ---- deel 3: vaarvenster, reisperiode en bedieningstijden ----
  // zondag 10 jan 2027: de draaibrug wordt op zondag niet bediend en er is geen omweg
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-10", "2027-01-10");
  Controleer(r.routes.size() == 1 && !r.routes[0].Mogelijk(), "zondag: draaibrug niet bediend, route niet mogelijk");
  if (!r.routes.empty())
    Controleer(Bevat(r.routes[0].redenen, "Draaibrug") || (Zoek(r.routes[0], "Draaibrug") &&
               Zoek(r.routes[0], "Draaibrug")->melding.Contains("geen bediening op 10 jan")),
               "reden: geen bediening op 10 jan");
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-11", "2027-01-11");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "maandag: route mogelijk");
  // drie weken: de zondagen zijn gewoon, geen melding
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-04", "2027-01-24");
  {
    const ::Object* d = r.routes.empty() ? nullptr : Zoek(r.routes[0], "Draaibrug");
    Controleer(d && r.routes[0].Mogelijk() && d->laag == 0,
               "drie weken: zondag dicht is gewoon, geen melding (" + (d ? d->melding : wxString()) + ")");
  }
  // vaartijd 18-22 uur: de brug is dan nooit bediend
  Schip avond = s;
  avond.vaar_van = 18 * 60;
  avond.vaar_tot = 22 * 60;
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, avond, {}, geen, "2027-01-11", "2027-01-12");
  Controleer(r.routes.size() == 1 && !r.routes[0].Mogelijk(), "vaartijd 18-22: brug buiten vaartijd, niet mogelijk");

  NtsBerichten nacht;
  nacht.LeesXml(Antwoord(
      // 's nachts geen bediening: telt niet bij vaartijd 08-20
      Bericht(10, 0, "ANNOUN",
              NtsObj("NLTST00000DRAAIB0001", "Draaibrug", "BRI",
                     Beperking("NOSERV", Periode("2027-01-01", "2027-01-31", "20:00", "08:00", "DAY")))) +
      // twee hele werkdagen dicht binnen drie weken: rood
      Bericht(11, 0, "ANNOUN",
              NtsObj("NLTST00000SLUISK0001", "Korte sluis", "LCK",
                     Beperking("OBSTRU", Periode("2027-01-12", "2027-01-13", nullptr, nullptr, "CON")))) +
      // één ochtend dicht binnen drie weken: let op
      Bericht(12, 0, "ANNOUN",
              NtsObj("NLTST00000HOOGBR0001", "Hoge brug", "BRI",
                     Beperking("CLEHEI", Periode("2027-01-15", "2027-01-15", "08:00", "12:00"), "250", "cm"))) +
      // stuk vaarweg 'gestremd' sinds 2024, zonder einde (zoals 't Hooft): nooit afsluiten
      Bericht(13, 0, "ANNOUN",
              Traject("haven(kom) van eiland Test", 52.00, 5.15,
                      Beperking("OBSTRU", Periode("2024-04-09", nullptr))),
              "2024-04-09", false)));
  nacht.Opschonen();
  net.ZetBerichten(&nacht);
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-04", "2027-01-24");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "stuk vaarweg 'gestremd' (oud, zonder einde) sluit niet af");
  if (!r.routes.empty()) {
    const Route& ro = r.routes[0];
    const ::Object* d = Zoek(ro, "Draaibrug");
    bool nachtregel = false;
    if (d)
      for (const auto& n : d->nts) nachtregel |= n.nummer == "2027/10";
    Controleer(!nachtregel, "'s nachts geen bediening telt niet (buiten vaartijd)");
    const ::Object* g = Zoek(ro, "Korte sluis");
    Controleer(g && g->laag == 1 && g->NtsErnst() == 2, "twee dagen dicht binnen drie weken: actie (rood)" + (g ? wxString::Format(" laag=%d ernst=%d ", g->laag, g->NtsErnst()) + g->melding : wxString(" niet op de route")));
    const ::Object* h = Zoek(ro, "Hoge brug");
    int e = -1;
    if (h)
      for (const auto& n : h->nts)
        if (n.nummer == "2027/12") e = n.ernst;
    Controleer(e == 1, wxString::Format("een ochtend te laag binnen drie weken: let op (%d)", e));
    const ::Object* t = nullptr;
    for (const auto& o : ro.objecten)
      if (o.naam.Contains("eiland Test")) t = &o;
    Controleer(t && t->NtsErnst() == 1, "oud bericht zonder einde: let op, geen actie");
  }
  // zelfde stuk vaarweg, wel recent en de hele reis: actie, maar niet afsluiten
  NtsBerichten vers;
  vers.LeesXml(Antwoord(Bericht(14, 0, "ANNOUN",
                                Traject("Testvaart km 3", 52.00, 5.15,
                                        Beperking("OBSTRU", Periode("2027-01-01", "2027-01-31", nullptr, nullptr, "CON"))))));
  net.ZetBerichten(&vers);
  r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "2027-01-11", "2027-01-11");
  Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "stuk vaarweg gestremd: route blijft, niet afgesloten");
  if (!r.routes.empty()) {
    const ::Object* t = nullptr;
    for (const auto& o : r.routes[0].objecten)
      if (o.naam.Contains("Testvaart km 3")) t = &o;
    Controleer(t && t->laag == 1 && t->NtsErnst() == 2, "stuk vaarweg gestremd: actie (rood) om zelf te beoordelen");
  }
  net.ZetBerichten(nullptr);

  wxFileName::Rmdir(map, wxPATH_RMDIR_RECURSIVE);
  printf(fouten ? "\n%d FOUT(EN)\n" : "\nalles goed\n", fouten);
  return fouten ? 1 : 0;
}
