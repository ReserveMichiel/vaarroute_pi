// Test: route die niet past voor het schip.
//
// Aanleiding (23-12-2026): naar een eindpunt achter twee lage bruggen
// (2,85 m) meldde de planner een sluis die je gewoon kunt omzeilen, en het
// verleggen van het eindpunt liet OpenCPN crashen (de lijst wees nog naar de
// vorige route). Dit kleine nagemaakte vaarwegnet heeft:
//   S ── kort, met een te kleine sluis ── M ── E ── lage vaste brug ── D
//    \── langer, zonder bezwaren ── N ──/  \
//                                         P (omweg M-P-E)   M ── F: brug zonder gegevens
// Brug zonder enige bekende opening (Koepoortsbrug Leiden, 23-12-2026): rode
// vlag, en vermijden als er een andere weg is.
#include <cmath>
#include <cstdio>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/wx.h>

#include "netwerk.h"
#include "ui.h"

namespace {
int fouten = 0;
void Controleer(bool goed, const wxString& wat) {
  printf("%s %s\n", goed ? "goed " : "FOUT ", (const char*)wat.utf8_str());
  if (!goed) fouten++;
}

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

wxString MaakNet() {
  wxString map = wxFileName::CreateTempFileName("net");
  wxRemoveFile(map);
  wxFileName::Mkdir(map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  // knopen: S(1) 5.00 · M(2) 5.10 · N(3) omweg · E(4) 5.20 · D(5) 5.30
  Schrijf(map, "vaarwegjunctie",
          Knoop(1, 5.00, 52.00) + "," + Knoop(2, 5.10, 52.00) + "," + Knoop(3, 5.05, 52.06) + "," +
              Knoop(4, 5.20, 52.00) + "," + Knoop(5, 5.30, 52.00) + "," + Knoop(6, 5.15, 51.94) +
              "," + Knoop(7, 5.10, 51.90));
  Schrijf(map, "vaarwegvak",
          Vak(10, 1, 2, 5.00, 52.00, 5.10, 52.00) + "," + Vak(11, 1, 3, 5.00, 52.00, 5.05, 52.06) +
              "," + Vak(12, 3, 2, 5.05, 52.06, 5.10, 52.00) + "," +
              Vak(13, 2, 4, 5.10, 52.00, 5.20, 52.00) + "," +
              Vak(14, 4, 5, 5.20, 52.00, 5.30, 52.00) + "," +
              Vak(15, 2, 6, 5.10, 52.00, 5.15, 51.94) + "," + Vak(16, 6, 4, 5.15, 51.94, 5.20, 52.00) +
              "," + Vak(17, 2, 7, 5.10, 52.00, 5.10, 51.90));
  // sluis op het korte stuk, met een kolk die te klein is voor 23 x 4,25 m
  Schrijf(map, "sluis",
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.05,52.00]},"
          "\"properties\":{\"id\":100,\"name\":\"Kleine sluis\",\"fairwaysectionid\":10}}");
  Schrijf(map, "sluiskolk",
          "{\"properties\":{\"id\":101,\"parentid\":100,\"fairwaysectionid\":10,\"length\":15,"
          "\"width\":3.5}}");
  // lage vaste brug op het laatste stuk: onvermijdelijk; en twee bruggen zonder
  // enige opening (geen gegevens): op M-E (er is een omweg) en op M-F (geen omweg)
  Schrijf(map, "brug",
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.25,52.00]},"
          "\"properties\":{\"id\":200,\"name\":\"Peterbrug\",\"fairwaysectionid\":14}},"
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.15,52.00]},"
          "\"properties\":{\"id\":201,\"name\":\"Koepoortsbrug\",\"fairwaysectionid\":13}},"
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.10,51.95]},"
          "\"properties\":{\"id\":202,\"name\":\"Onbekende brug\",\"fairwaysectionid\":17}}");
  Schrijf(map, "opening",
          "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[5.25,52.00]},"
          "\"properties\":{\"id\":300,\"parentid\":200,\"fairwaysectionid\":14,\"name\":\"Peterbrug\","
          "\"type\":\"VST\",\"parentgeotype\":\"bridge\",\"clearanceheightclosed\":2.85,\"width\":10}}");
  for (const char* leeg : {"max_afmeting", "vaarweg", "isrs", "meldpunt", "vts_centrale", "vts_sector"})
    Schrijf(map, leeg, "");
  return map;
}

bool Bevat(const wxArrayString& a, const wxString& t) {
  for (const auto& x : a)
    if (x.Contains(t)) return true;
  return false;
}
}  // namespace

class App : public wxApp {
public:
  bool OnInit() override {
    wxString map = MaakNet();
    Netwerk net;
    wxString fout;
    Controleer(net.Laad(map, &fout), "nagemaakt vaarwegnet ingelezen " + fout);
    Schip s;
    s.kruiphoogte = 3.30;
    wxArrayString geen;

    // naar E: past, via de omweg (de sluis wordt vermeden)
    Reis r = net.Plan(LL{5.00, 52.00}, LL{5.20, 52.00}, s, {}, geen, "", "");
    Controleer(!r.routes.empty() && r.routes[0].Mogelijk(), "naar E: route mogelijk (omweg om de sluis)");

    // naar E: niet langs de brug zonder gegevens als de omweg kan
    bool koepoort = false;
    if (!r.routes.empty())
      for (const auto& o : r.routes[0].objecten) koepoort |= o.naam == "Koepoortsbrug";
    Controleer(!koepoort, "naar E: om de brug zonder gegevens heen (omweg via P)");

    // naar F: alleen langs een brug zonder gegevens: wel mogelijk, maar rode vlag
    r = net.Plan(LL{5.00, 52.00}, LL{5.10, 51.90}, s, {}, geen, "", "");
    bool vlag = false;
    if (!r.routes.empty())
      for (const auto& o : r.routes[0].objecten)
        if (o.naam == "Onbekende brug") vlag = o.laag == 1 && o.melding.Contains("onbekend");
    Controleer(vlag, "naar F: brug zonder gegevens is een rode vlag (actie)");

    // naar D: niet mogelijk, alleen de brug is het bezwaar, niet de sluis
    r = net.Plan(LL{5.00, 52.00}, LL{5.30, 52.00}, s, {}, geen, "", "");
    Controleer(r.routes.size() == 1 && !r.routes[0].Mogelijk(), "naar D: niet mogelijk");
    if (!r.routes.empty()) {
      const Route& ro = r.routes[0];
      Controleer(Bevat(ro.redenen, "Peterbrug"), "reden: de lage brug");
      Controleer(!Bevat(ro.redenen, "Kleine sluis"), "de sluis die je kunt omzeilen staat er niet bij");
      bool sluis = false;
      for (const auto& o : ro.objecten) sluis |= o.naam == "Kleine sluis";
      Controleer(!sluis, "de route gaat om de sluis heen");
      double brug_km = -1;
      for (const auto& o : ro.objecten)
        if (o.naam == "Peterbrug") brug_km = o.km;
      Controleer(ro.vast_km >= 0 && std::fabs(ro.vast_km - brug_km) < 0.01,
                 wxString::Format("de route loopt vast bij de brug (km %.1f)", ro.vast_km));
      Controleer(ro.vast_km < ro.km, "en daarna gaat de route nog verder (rood op de kaart)");
    }

    // lijst: rijen die naar een verdwenen route wijzen mogen niet crashen
    auto* frame = new wxFrame(nullptr, wxID_ANY, "lijst", wxDefaultPosition, wxSize(400, 600));
    auto* lijst = new ui::ObjectLijst(frame, [](const ui::ObjectLijst::Rij&) {});
    frame->Show();
    if (!r.routes.empty()) {
      Route oud = r.routes[0];
      std::vector<ui::ObjectLijst::Rij> rijen;
      for (size_t i = 0; i < oud.objecten.size(); i++) {
        ui::ObjectLijst::Rij x;
        x.index = (int)i;
        rijen.push_back(x);
      }
      lijst->Zet(&oud, rijen, nullptr);
      frame->SetSize(wxSize(420, 620));
      wxYield();
      oud.objecten.clear();  // de route is vervangen; de rijen zijn er nog
      frame->SetSize(wxSize(380, 580));
      lijst->Refresh();
      lijst->Update();
      wxYield();
      Controleer(true, "lijst met verouderde rijen: geen crash bij nieuwe maat en tekenen");
      lijst->Zet(nullptr, {}, nullptr);
    }
    frame->Destroy();
    wxFileName::Rmdir(map, wxPATH_RMDIR_RECURSIVE);
    printf(fouten ? "\n%d FOUT(EN)\n" : "\nalles goed\n", fouten);
    m_uit = fouten ? 1 : 0;
    CallAfter([this] { ExitMainLoop(); });
    return true;
  }
  int OnRun() override {
    wxApp::OnRun();
    return m_uit;
  }

private:
  int m_uit = 0;
};

wxIMPLEMENT_APP(App);
