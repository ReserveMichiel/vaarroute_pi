// Vaarroute plugin voor OpenCPN: routeplanner voor de Nederlandse binnenwateren.
// License: GPLv3+
#include "vaarroute_pi.h"

#include <cmath>
#include <string>

#include <wx/aui/aui.h>
#include <wx/valnum.h>
#include <wx/fileconf.h>
#include <wx/ffile.h>
#include <wx/filename.h>

#include "afsluiten.h"
#include "gegevens.h"
#include "icoon.h"
#include "pidc.h"
#include "routepaneel.h"
#include "ligplekvenster.h"

#define U(s) wxString::FromUTF8(s)

extern "C" DECL_EXP opencpn_plugin* create_pi(void* ppimgr) { return new VaarroutePi(ppimgr); }
extern "C" DECL_EXP void destroy_pi(opencpn_plugin* p) { delete p; }

namespace {

/// Een lijn over de kaart tekenen, veilig. Elk stuk wordt in dubbele precisie
/// omgerekend en bijgesneden tot een ruim kader om het scherm; punten die OpenCPN
/// niet kan omrekenen worden overgeslagen. Zo kunnen er nooit lijnen 'naar
/// oneindig' over de kaart schieten, ook niet ver ingezoomd.
void Polylijn(piDC& dc, PlugIn_ViewPort* vp, const std::vector<std::pair<double, double>>& lls) {
  const double W = std::max(1, vp->pix_width), H = std::max(1, vp->pix_height);
  const double x0 = -W, x1 = 2 * W, y0 = -H, y1 = 2 * H;
  std::vector<wxPoint> run;
  auto teken = [&]() {
    if (run.size() >= 2) dc.DrawLines((int)run.size(), run.data());
    run.clear();
  };
  // NB: uitgezoomd vallen veel routepunten op dezelfde pixel; die worden hieronder
  // samengevoegd, anders geeft piDC (OpenGL, dikke lijn) lange strepen over de kaart.
  auto naar = [](double x, double y) { return wxPoint((int)std::lround(x), (int)std::lround(y)); };
  bool vorige_ok = false;
  wxPoint2DDouble a;
  for (const auto& ll : lls) {
    wxPoint2DDouble b;
    bool ok = std::isfinite(ll.first) && std::isfinite(ll.second) && std::fabs(ll.first) <= 85 &&
              std::fabs(ll.second) <= 180;
    if (ok) {
      GetDoubleCanvasPixLL(vp, &b, ll.first, ll.second);
      ok = std::isfinite(b.m_x) && std::isfinite(b.m_y) && std::fabs(b.m_x) < 1e8 &&
           std::fabs(b.m_y) < 1e8;
    }
    if (!ok) {
      teken();
      vorige_ok = false;
      continue;
    }
    if (vorige_ok) {
      // Liang-Barsky: stuk a-b bijsnijden tot het kader
      double dx = b.m_x - a.m_x, dy = b.m_y - a.m_y, t0 = 0, t1 = 1;
      bool zichtbaar = true;
      const double pp[4] = {-dx, dx, -dy, dy};
      const double qq[4] = {a.m_x - x0, x1 - a.m_x, a.m_y - y0, y1 - a.m_y};
      for (int k = 0; k < 4 && zichtbaar; k++) {
        if (pp[k] == 0) {
          if (qq[k] < 0) zichtbaar = false;
        } else {
          double t = qq[k] / pp[k];
          if (pp[k] < 0) {
            if (t > t1) zichtbaar = false; else if (t > t0) t0 = t;
          } else {
            if (t < t0) zichtbaar = false; else if (t < t1) t1 = t;
          }
        }
      }
      if (!zichtbaar) {
        teken();
      } else {
        wxPoint pa = naar(a.m_x + t0 * dx, a.m_y + t0 * dy);
        wxPoint pb = naar(a.m_x + t1 * dx, a.m_y + t1 * dy);
        if (run.empty() || t0 > 0 || run.back() != pa) {
          teken();
          run.push_back(pa);
        }
        // geen stukken van lengte nul: dikke lijnen in OpenGL schieten daar uit de bocht
        if (pb != run.back()) run.push_back(pb);
        if (t1 < 1) teken();  // stuk verlaat het kader
      }
    }
    a = b;
    vorige_ok = true;
  }
  teken();
}
const char* PANEEL_NAAM = "VaarroutePaneel";

wxString DataMap() {
  wxString d = GetPluginDataDir("vaarroute_pi");
  wxFileName fn(d, "");
  fn.AppendDir("data");
  return fn.GetPath();
}
}  // namespace

VaarroutePi::VaarroutePi(void* ppimgr) : opencpn_plugin_118(ppimgr) {
  m_icoon = MaakPluginIcoon(32);
}

int VaarroutePi::GetAPIVersionMajor() { return atoi(API_VERSION); }
int VaarroutePi::GetAPIVersionMinor() {
  std::string v(API_VERSION);
  return atoi(v.substr(v.find('.') + 1).c_str());
}
int VaarroutePi::GetPlugInVersionMajor() { return PLUGIN_VERSION_MAJOR; }
int VaarroutePi::GetPlugInVersionMinor() { return PLUGIN_VERSION_MINOR; }
int VaarroutePi::GetPlugInVersionPatch() { return PLUGIN_VERSION_PATCH; }
int VaarroutePi::GetPlugInVersionPost() { return PLUGIN_VERSION_TWEAK; }
const char* VaarroutePi::GetPlugInVersionPre() { return PKG_PRERELEASE; }
const char* VaarroutePi::GetPlugInVersionBuild() { return PKG_BUILD_INFO; }
wxBitmap* VaarroutePi::GetPlugInBitmap() { return &m_icoon; }
wxString VaarroutePi::GetCommonName() { return PLUGIN_API_NAME; }
wxString VaarroutePi::GetShortDescription() {
  return "Routeplanner voor de Nederlandse binnenwateren";
}
wxString VaarroutePi::GetLongDescription() {
  return U("Toont bruggen, sluizen, marifoonsectoren en stremmingen langs de route,\n"
           "gefilterd op het eigen schip en de reisperiode.\n"
           "Hulpmiddel, geen navigatiemiddel. Gegevens: Rijkswaterstaat (CC0).");
}

int VaarroutePi::Init() {
  wxString map = DataMap();
  wxString svg = map + wxFileName::GetPathSeparator() + "vaarroute.svg";
  wxString svg_aan = map + wxFileName::GetPathSeparator() + "vaarroute_aan.svg";
  m_tool_id = InsertPlugInToolSVG("Vaarroute", svg, svg_aan, svg_aan, wxITEM_CHECK,
                                  "Vaarroute", "Routepaneel tonen of verbergen", nullptr,
                                  -1, 0, this);

  // Het paneel moet een kind zijn van het hoofdvenster dat de AUI-manager
  // beheert, niet van het kaartvenster (dat tekent er anders overheen).
  wxAuiManager* aui = GetFrameAuiManager();
  wxWindow* ouder = aui && aui->GetManagedWindow() ? aui->GetManagedWindow()
                                                   : GetOCPNCanvasWindow()->GetParent();
  m_paneel = new RoutePaneel(ouder, this);
  if (aui) {
    aui->AddPane(m_paneel, wxAuiPaneInfo()
                               .Name(PANEEL_NAAM)
                               .Caption("Vaarroute")
                               .Right()
                               .Layer(1)
                               .BestSize(m_paneel->FromDIP(wxSize(380, 640)))
                               .MinSize(m_paneel->FromDIP(wxSize(280, 300)))
                               .FloatingSize(m_paneel->FromDIP(wxSize(380, 640)))
                               .CloseButton(true)
                               .Hide());
    aui->Update();
  }

  LeesSchip();
  m_paneel->ToonSchip();  // het label is al getekend voordat het schip was ingelezen

  // rechts klikken op de kaart: start, via, eindig hier
  static wxMenu dummy;
  m_menu_start = AddCanvasContextMenuItem(new wxMenuItem(&dummy, -1, "Vaarroute: start hier"), this);
  m_menu_via = AddCanvasContextMenuItem(new wxMenuItem(&dummy, -1, "Vaarroute: via hier"), this);
  m_menu_eind = AddCanvasContextMenuItem(new wxMenuItem(&dummy, -1, "Vaarroute: eindig hier"), this);
  m_menu_plek = AddCanvasContextMenuItem(
      new wxMenuItem(&dummy, -1, U("Vaarroute: bewaar als plaats…")), this);

  // vaarweggegevens: kort na het starten controleren (hooguit 1x per dag)
  wxString prive = *GetpPrivateApplicationDataLocation();
  wxFileName dm(prive, "");
  dm.AppendDir("plugins");
  dm.AppendDir("vaarroute_pi");
  dm.AppendDir("fis");
  m_gegevens = new Gegevens(dm.GetPath());
  wxFileName pf(prive, "plekken.json");
  pf.AppendDir("plugins");
  pf.AppendDir("vaarroute_pi");
  m_plekken.reset(new Plekken(pf.GetFullPath()));
  m_plekken->Laad();
  wxFileName rf(prive, "reizen.json");
  rf.AppendDir("plugins");
  rf.AppendDir("vaarroute_pi");
  m_reizen.reset(new Reizen(rf.GetFullPath()));
  m_reizen->Laad();
  wxFileName lf(prive, "");
  lf.AppendDir("plugins");
  lf.AppendDir("vaarroute_pi");
  lf.AppendDir("lvbhb");
  m_lvbhb.reset(new Lvbhb(lf.GetPath()));
  m_lvbhb->Laad();
  m_lvbhb->wacht = [this] {
    return (m_gegevens && m_gegevens->Bezig()) || (m_nts_ophalen && m_nts_ophalen->Bezig());
  };
  wxFileName nf(prive, "");
  nf.AppendDir("plugins");
  nf.AppendDir("vaarroute_pi");
  nf.AppendDir("nts");
  m_nts_ophalen.reset(new NtsOphalen(nf.GetPath()));
  m_nts_ophalen->wacht = [this] { return m_gegevens && m_gegevens->Bezig(); };
  // buitenland: wekelijks omgezet door GitHub (tools/euris_omzetten.py)
  {
    wxFileConfig* c = GetOCPNConfigObject();
    if (c) {
      c->SetPath("/PlugIns/Vaarroute");
      c->Read("Buitenland", &m_buitenland, true);
    }
    wxFileName ef(prive, "");
    ef.AppendDir("plugins");
    ef.AppendDir("vaarroute_pi");
    ef.AppendDir("euris");
    m_euris.reset(new EurisOphalen(
        ef.GetPath(), "https://github.com/ReserveMichiel/vaarroute_pi/releases/download/euris-data/euris.zip"));
    m_euris->wacht = [this] {
      return (m_gegevens && m_gegevens->Bezig()) || (m_nts_ophalen && m_nts_ophalen->Bezig()) ||
             m_laad_bezig;
    };
    m_euris->melding = [this](const wxString& tekst, bool klaar, bool vernieuwd) {
      if (klaar && vernieuwd) LaadNetwerk();
      if (m_paneel) m_paneel->ZetBuitenlandStatus(klaar ? (vernieuwd ? BuitenlandStatus() : tekst) : tekst, !klaar);
    };
  }
  m_nts_ophalen->melding = [this](const wxString& tekst, bool klaar, bool vernieuwd) {
    if (!m_paneel) return;
    if (klaar && vernieuwd) {
      LeesBerichten();
  if (m_paneel) m_paneel->ZetBuitenlandStatus(BuitenlandStatus(), false);
    } else if (klaar) {
      m_paneel->ZetBerichtenStatus(tekst + (m_berichten ? U(" · ") + BerichtenStatus() : wxString()), false);
    } else {
      m_paneel->ZetBerichtenStatus(tekst, true);
    }
  };
  LeesBerichten();
  m_lvbhb->gewijzigd = [this] {
    Herteken();
    LigplekVenster::WerkBij();
  };
  m_gegevens->melding = [this](const wxString& tekst, bool klaar, bool vernieuwd) {
    if (m_paneel) m_paneel->ZetGegevensStatus(tekst, !klaar);
    if (klaar && (vernieuwd || !NetwerkKlaar()) && m_gegevens->Compleet()) LaadNetwerk();
  };
  if (m_gegevens->Compleet()) LaadNetwerk();
  if (m_paneel) {
    wxDateTime t = m_gegevens->LaatsteControle();
    m_paneel->ZetGegevensStatus(t.IsValid() ? U("Vaarweggegevens van ") + Datum(t)
                                            : U("Nog geen vaarweggegevens"),
                                false);
  }
  m_start_timer.SetOwner(this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
    if (m_gegevens) m_gegevens->Controleer(false);
    if (m_lvbhb) m_lvbhb->Controleer(false);
    if (m_nts_ophalen) m_nts_ophalen->Controleer(false);
    if (m_euris && m_buitenland) m_euris->Controleer(false);
  }, m_start_timer.GetId());
  m_start_timer.StartOnce(15000);

  return WANTS_OVERLAY_CALLBACK | WANTS_OPENGL_OVERLAY_CALLBACK | INSTALLS_TOOLBAR_TOOL |
         WANTS_NMEA_EVENTS | USES_AUI_MANAGER | WANTS_CONFIG | WANTS_MOUSE_EVENTS |
         WANTS_CURSOR_LATLON | WANTS_KEYBOARD_EVENTS;
}

bool VaarroutePi::DeInit() {
  m_start_timer.Stop();
  LigplekVenster::Sluit();
  if (m_lvbhb) {
    m_lvbhb->gewijzigd = nullptr;
    m_lvbhb->Stop();
    m_lvbhb.reset();
  }
  if (m_nts_ophalen) {
    m_nts_ophalen->melding = nullptr;
    m_nts_ophalen->Stop();
  }
  if (m_euris) {
    m_euris->melding = nullptr;
    m_euris->Stop();
  }
  if (m_laad.joinable()) m_laad.join();
  if (m_nts_lees.joinable()) m_nts_lees.join();
  DeletePendingEvents();
  if (m_netwerk) m_netwerk->ZetBerichten(nullptr);
  m_nts_ophalen.reset();
  for (int id : {m_menu_start, m_menu_via, m_menu_eind, m_menu_plek})
    if (id >= 0) RemoveCanvasContextMenuItem(id);
  if (m_gegevens) {
    m_gegevens->melding = nullptr;
    delete m_gegevens;
    m_gegevens = nullptr;
  }
  if (m_paneel) {
    m_paneel->Afsluiten();  // eerst loskoppelen, dan pas weggooien
    VerwijderPaneel(GetFrameAuiManager(), m_paneel);  // zonder aui->Update(): zie afsluiten.h
    m_paneel = nullptr;
  }
  return true;
}

bool VaarroutePi::LaadReis(const wxString& pad, bool melden) {
  Reis nieuw;
  wxString fout;
  if (!nieuw.Laad(pad, &fout)) {
    if (melden) wxMessageBox(fout, "Vaarroute", wxOK | wxICON_WARNING);
    return false;
  }
  if (m_paneel) m_paneel->LosVanReis();  // eerst loskoppelen: de oude routes verdwijnen
  m_reis = nieuw;
  m_reis_geladen = true;
  m_geselecteerd = -1;
  wxFileConfig* conf = GetOCPNConfigObject();
  if (conf && melden) {
    conf->SetPath("/PlugIns/Vaarroute");
    conf->Write("Reis", pad);
  }
  if (m_paneel) m_paneel->ToonReis(&m_reis);
  Herteken();
  return true;
}

void VaarroutePi::ToonPaneel(bool tonen) {
  wxAuiManager* aui = GetFrameAuiManager();
  if (!aui || !m_paneel) return;
  aui->GetPane(m_paneel).Show(tonen);
  aui->Update();
  SetToolbarItemState(m_tool_id, tonen);
}

void VaarroutePi::OnToolbarToolCallback(int) {
  wxAuiManager* aui = GetFrameAuiManager();
  if (!aui || !m_paneel) return;
  ToonPaneel(!aui->GetPane(m_paneel).IsShown());
}

void VaarroutePi::UpdateAuiStatus() {
  wxAuiManager* aui = GetFrameAuiManager();
  if (aui && m_paneel) SetToolbarItemState(m_tool_id, aui->GetPane(m_paneel).IsShown());
}

void VaarroutePi::SetPositionFixEx(PlugIn_Position_Fix_Ex& pfix) {
  if (!std::isnan(pfix.Lat) && !std::isnan(pfix.Lon) && (pfix.Lat != 0 || pfix.Lon != 0)) {
    m_pos_lat = pfix.Lat;
    m_pos_lon = pfix.Lon;
    m_pos_ok = true;
    m_pos_tijd = wxGetLocalTimeMillis();
  }
  if (!m_reis_geladen || !m_paneel || std::isnan(pfix.Lat) || std::isnan(pfix.Lon)) return;
  int ri = m_paneel->GekozenRoute();
  if (ri < 0 || ri >= (int)m_reis.routes.size()) return;
  double afstand = 0;
  double km = m_reis.routes[ri].KmLangsRoute(pfix.Lat, pfix.Lon, &afstand);
  m_paneel->ZetPositie(km, std::isnan(pfix.Sog) ? 0 : pfix.Sog, afstand < 0.5);
}

void VaarroutePi::Herteken() { RequestRefresh(GetOCPNCanvasWindow()); }

void VaarroutePi::SpringNaar(double lat, double lon, int object_index) {
  m_geselecteerd = object_index;
  // kaart verschuiven, zoomniveau houden zoals het is
  if (m_schaal > 0)
    JumpToPosition(lat, lon, m_schaal);
  Herteken();
}

void VaarroutePi::GegevensBijwerken() {
  if (m_gegevens && !m_gegevens->Bezig()) m_gegevens->Controleer(true);
  if (m_nts_ophalen) m_nts_ophalen->Controleer(true);  // wacht zelf tot de vaarweggegevens klaar zijn
  if (m_euris && m_buitenland) m_euris->Controleer(true);
}

void VaarroutePi::ZetBuitenland(bool aan) {
  if (aan == m_buitenland) return;
  m_buitenland = aan;
  wxFileConfig* c = GetOCPNConfigObject();
  if (c) {
    c->SetPath("/PlugIns/Vaarroute");
    c->Write("Buitenland", m_buitenland);
  }
  if (aan && m_euris && !m_euris->Aanwezig()) m_euris->Controleer(true);  // daarna opnieuw inlezen
  LaadNetwerk();
  if (m_paneel) m_paneel->ZetBuitenlandStatus(BuitenlandStatus(), false);
}

wxString VaarroutePi::BuitenlandStatus() const {
  if (!m_buitenland || !m_euris) return wxString();
  if (!m_euris->Aanwezig()) return U("Buitenland (EuRIS): nog niet opgehaald");
  wxDateTime t = m_euris->Bron();
  return U("België, Duitsland, Frankrijk (EuRIS)") + (t.IsValid() ? U(" van ") + Datum(t) : wxString());
}

wxString VaarroutePi::BerichtenStatus() const {
  if (!m_berichten || !m_nts_ophalen) return U("Nog geen scheepvaartberichten");
  wxDateTime t = m_nts_ophalen->LaatsteControle(), tot = m_nts_ophalen->Tot();
  static const char* M[12] = {"jan", "feb", "mrt", "apr", "mei", "jun",
                              "jul", "aug", "sep", "okt", "nov", "dec"};
  wxString s = wxString::Format(U("%zu scheepvaartberichten"), m_berichten->Alle().size());
  if (t.IsValid()) s += U(" van ") + Datum(t);
  if (tot.IsValid()) s += wxString::Format(U(" · t/m %d %s"), tot.GetDay(), M[tot.GetMonth()]);
  return s;
}

// Berichten op de achtergrond inlezen (paar honderd ms) en aan het netwerk geven.
void VaarroutePi::LeesBerichten() {
  if (m_nts_lees_bezig || !m_nts_ophalen) return;
  if (m_nts_lees.joinable()) m_nts_lees.join();
  m_nts_lees_bezig = true;
  wxString map = m_nts_ophalen->Map();
  m_nts_lees = std::thread([this, map] {
    auto* b = new NtsBerichten;
    bool ok = b->LeesMap(map);
    if (ok) b->Opschonen();
    CallAfter([this, b, ok] {
      m_nts_lees_bezig = false;
      if (ok) {
        if (m_netwerk) m_netwerk->ZetBerichten(b);  // eerst omzetten, dan de oude weg
        m_berichten.reset(b);
      } else {
        delete b;
      }
      if (m_paneel) m_paneel->ZetBerichtenStatus(BerichtenStatus(), false);
    });
  });
}

// Netwerk op de achtergrond inlezen (een paar seconden); daarna kan er gepland worden.
void VaarroutePi::LaadNetwerk() {
  if (m_laad_bezig || !m_gegevens) return;
  if (m_laad.joinable()) m_laad.join();
  m_laad_bezig = true;
  if (m_paneel) m_paneel->ZetNetwerkStatus(U("Vaarwegnet inlezen…"));
  wxString map = m_gegevens->Map();
  wxString extra = m_buitenland && m_euris && m_euris->Aanwezig() ? m_euris->Map() : wxString();
  m_laad = std::thread([this, map, extra] {
    auto n = new Netwerk;
    wxString fout;
    bool ok = n->Laad(map, &fout, extra);
    CallAfter([this, n, ok, fout] {
      m_laad_bezig = false;
      if (ok) {
        m_netwerk.reset(n);
        m_netwerk->ZetBerichten(m_berichten.get());
        if (m_paneel) {
          m_paneel->ZetNetwerkStatus("");
          m_paneel->ZetVaarwegnamen(m_netwerk->Vaarwegnamen());
        }
      } else {
        delete n;
        if (m_paneel) m_paneel->ZetNetwerkStatus("Vaarwegnet niet te lezen: " + fout);
      }
    });
  });
}

void VaarroutePi::LeesSchip() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  c->SetPath("/PlugIns/Vaarroute/Schip");
  c->Read("Naam", &m_schip.naam, m_schip.naam);
  c->Read("Lengte", &m_schip.lengte, m_schip.lengte);
  c->Read("Breedte", &m_schip.breedte, m_schip.breedte);
  c->Read("Hoogte", &m_schip.hoogte, m_schip.hoogte);
  c->Read("Diepgang", &m_schip.diepgang, m_schip.diepgang);
  c->Read("Kruiphoogte", &m_schip.kruiphoogte, m_schip.kruiphoogte);
  c->Read("Kruissnelheid", &m_schip.kruissnelheid, m_schip.kruissnelheid);
  c->Read("VaartVan", &m_schip.vaar_van, m_schip.vaar_van);
  c->Read("VaartTot", &m_schip.vaar_tot, m_schip.vaar_tot);
  if (m_schip.vaar_van < 0 || m_schip.vaar_tot > 24 * 60 || m_schip.vaar_tot <= m_schip.vaar_van) {
    m_schip.vaar_van = 8 * 60;
    m_schip.vaar_tot = 20 * 60;
  }
}

void VaarroutePi::BewaarSchip() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  c->SetPath("/PlugIns/Vaarroute/Schip");
  c->Write("Naam", m_schip.naam);
  c->Write("Lengte", m_schip.lengte);
  c->Write("Breedte", m_schip.breedte);
  c->Write("Hoogte", m_schip.hoogte);
  c->Write("Diepgang", m_schip.diepgang);
  c->Write("Kruiphoogte", m_schip.kruiphoogte);
  c->Write("Kruissnelheid", m_schip.kruissnelheid);
  c->Write("VaartVan", m_schip.vaar_van);
  c->Write("VaartTot", m_schip.vaar_tot);
  c->DeleteEntry("Vergunningen");
  c->Flush();
}

// Eenvoudig venster voor de scheepsgegevens.
void VaarroutePi::BewerkSchip() {
  wxDialog dlg(m_paneel, wxID_ANY, "Schip");
  auto* g = new wxFlexGridSizer(2, 6, 10);
  g->AddGrowableCol(1);
  auto getal = [](double v) {
    wxString t = wxString::FromCDouble(v, 2);
    t.Replace(".", ",");
    return t;
  };
  wxString snelheid = "Kruissnelheid (" + SnelheidEenheid() + ")";
  struct Veld {
    wxString label;
    wxString waarde;
    wxTextCtrl* ctrl;
  } velden[] = {{"Naam", m_schip.naam, nullptr},
                {"Lengte (m)", getal(m_schip.lengte), nullptr},
                {"Breedte (m)", getal(m_schip.breedte), nullptr},
                {"Hoogte boven water (m)", getal(m_schip.hoogte), nullptr},
                {"Kruiphoogte (m)", m_schip.kruiphoogte > 0 ? getal(m_schip.kruiphoogte) : "",
                 nullptr},
                {"Diepgang (m)", getal(m_schip.diepgang), nullptr},
                {snelheid, getal(toUsrSpeed_Plugin(m_schip.kruissnelheid, -1)), nullptr}};
  for (auto& v : velden) {
    g->Add(new wxStaticText(&dlg, wxID_ANY, v.label), 0, wxALIGN_CENTER_VERTICAL);
    v.ctrl = new wxTextCtrl(&dlg, wxID_ANY, v.waarde);
    g->Add(v.ctrl, 1, wxEXPAND);
  }
  // vaarvenster: tussen welke tijden er gevaren wordt
  auto klok = [](int m) { return wxString::Format("%02d:%02d", m / 60, m % 60); };
  g->Add(new wxStaticText(&dlg, wxID_ANY, "Vaartijd"), 0, wxALIGN_CENTER_VERTICAL);
  auto* tijden = new wxBoxSizer(wxHORIZONTAL);
  auto* vaar_van = new wxTextCtrl(&dlg, wxID_ANY, klok(m_schip.vaar_van));
  auto* vaar_tot = new wxTextCtrl(&dlg, wxID_ANY, klok(m_schip.vaar_tot));
  tijden->Add(vaar_van, 1);
  tijden->Add(new wxStaticText(&dlg, wxID_ANY, U(" tot ")), 0, wxALIGN_CENTER_VERTICAL);
  tijden->Add(vaar_tot, 1);
  g->Add(tijden, 1, wxEXPAND);
  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  hoofd->Add(g, 1, wxEXPAND | wxALL, 12);
  auto* uitleg = new wxStaticText(
      &dlg, wxID_ANY,
      U("Hoogte: zoals je normaal vaart (bijv. met staande mast).\n"
        "Kruiphoogte: met alles gestreken (mast, tent, bimini); leeg als je niets kunt strijken.\n"
        "De planner rekent met de laagste van de twee en meldt waar je op kruiphoogte moet.\n"
        "Vaartijd: tussen welke tijden je vaart (bijv. 08:00 tot 17:00 in de winter). Wat alleen\n"
        "daarbuiten dicht is, telt niet mee."));
  uitleg->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  hoofd->Add(uitleg, 0, wxLEFT | wxRIGHT, 12);
  hoofd->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 12);
  dlg.SetSizerAndFit(hoofd);
  if (dlg.ShowModal() != wxID_OK) return;
  auto lees = [](wxTextCtrl* t, double standaard) {
    wxString s = t->GetValue().Strip(wxString::both);
    s.Replace(",", ".");
    double v;
    return s.ToCDouble(&v) && v > 0 ? v : standaard;
  };
  m_schip.naam = velden[0].ctrl->GetValue();
  m_schip.lengte = lees(velden[1].ctrl, m_schip.lengte);
  m_schip.breedte = lees(velden[2].ctrl, m_schip.breedte);
  m_schip.hoogte = lees(velden[3].ctrl, m_schip.hoogte);
  m_schip.kruiphoogte = lees(velden[4].ctrl, 0);
  if (m_schip.kruiphoogte >= m_schip.hoogte) m_schip.kruiphoogte = 0;
  m_schip.diepgang = lees(velden[5].ctrl, m_schip.diepgang);
  double kn = fromUsrSpeed_Plugin(lees(velden[6].ctrl, toUsrSpeed_Plugin(m_schip.kruissnelheid, -1)), -1);
  if (kn > 0) m_schip.kruissnelheid = kn;
  auto minuten = [](wxString t, int standaard) {  // "8", "8:30", "08.30", "830"
    t = t.Strip(wxString::both);
    t.Replace(".", ":");
    long u = -1, m = 0;
    if (t.Contains(":")) {
      if (!t.BeforeFirst(':').ToLong(&u) || !t.AfterFirst(':').ToLong(&m)) return standaard;
    } else if (t.ToLong(&u) && u > 24) {
      m = u % 100;
      u /= 100;
    }
    if (u < 0 || u > 24 || m < 0 || m > 59 || u * 60 + m > 24 * 60) return standaard;
    return (int)(u * 60 + m);
  };
  int vv = minuten(vaar_van->GetValue(), m_schip.vaar_van);
  int vt = minuten(vaar_tot->GetValue(), m_schip.vaar_tot);
  if (vt > vv) {
    m_schip.vaar_van = vv;
    m_schip.vaar_tot = vt;
  }
  BewaarSchip();
  if (m_paneel) m_paneel->ToonSchip();
}

bool VaarroutePi::MijnPositie(double* lat, double* lon) const {
  if (!m_pos_ok || wxGetLocalTimeMillis() - m_pos_tijd > 60000) return false;
  *lat = m_pos_lat;
  *lon = m_pos_lon;
  return true;
}

bool VaarroutePi::KiesPlek(const wxString& titel, Plek* uit) {
  if (!m_plekken) return false;
  Plek lv;
  int i = PlekkenVenster(
      m_paneel, m_plekken.get(), true, titel, [this] { Herteken(); },
      [this](const Plek& p) { SpringNaar(p.lat, p.lon, m_geselecteerd); }, m_lvbhb.get(),
      m_schip.diepgang, &lv);
  if (i == -2) {  // een LVBHB-ligplek
    *uit = lv;
    return true;
  }
  if (i < 0) return false;
  m_plekken->Gebruikt(i);
  m_plekken->Bewaar();
  *uit = m_plekken->Alle()[i];
  return true;
}

bool VaarroutePi::BewaarPlek(double lat, double lon, wxString* naam) {
  if (!m_plekken) return false;
  Plek p;
  p.lat = lat;
  p.lon = lon;
  if (!BewerkPlek(m_paneel ? (wxWindow*)m_paneel : GetOCPNCanvasWindow(), &p, true))
    return false;
  int i = m_plekken->Voeg(p);
  m_plekken->Gebruikt(i);
  if (!m_plekken->Bewaar())
    wxMessageBox("De plaats kon niet worden bewaard.", "Vaarroute", wxOK | wxICON_WARNING);
  *naam = p.naam;
  Herteken();
  return true;
}

void VaarroutePi::BeheerPlekken() {
  if (!m_plekken) return;
  PlekkenVenster(
      m_paneel, m_plekken.get(), false, "Plaatsen", [this] { Herteken(); },
      [this](const Plek& p) { SpringNaar(p.lat, p.lon, m_geselecteerd); }, m_lvbhb.get(),
      m_schip.diepgang);
}

wxArrayString VaarroutePi::Vaarwegnamen() const {
  return NetwerkKlaar() ? m_netwerk->Vaarwegnamen() : wxArrayString();
}

wxString VaarroutePi::Plan(const LL& van, const LL& naar, const std::vector<LL>& via,
                           const wxArrayString& via_vaarweg, const wxDateTime& start,
                           const wxDateTime& eind) {
  if (!NetwerkKlaar()) return U("Het vaarwegnet is nog niet ingelezen.");
  double dv = 0, dn = 0;
  m_netwerk->Snap(van, &dv);
  m_netwerk->Snap(naar, &dn);
  Reis r = m_netwerk->Plan(van, naar, m_schip, via, via_vaarweg, start.FormatISODate(),
                           eind.FormatISODate());
  if (r.routes.empty()) return U("Geen route gevonden tussen deze punten.");
  r.kruissnelheid = m_schip.kruissnelheid;
  wxString waarschuwing;
  if (!m_berichten) {
    waarschuwing = U("Nog geen scheepvaartberichten: stremmingen zijn niet meegenomen.");
  } else if (m_nts_ophalen && m_nts_ophalen->Tot().IsValid() && eind > m_nts_ophalen->Tot()) {
    waarschuwing = U("Scheepvaartberichten zijn opgevraagd tot ") + m_nts_ophalen->Tot().FormatISODate() +
                   U("; daarna niet meegenomen.");
  }
  if (m_nts_ophalen) m_nts_ophalen->Controleer(false);  // ouder dan een dag: op de achtergrond verversen
  if (dv > 1.0 || dn > 1.0)
    waarschuwing += (waarschuwing.IsEmpty() ? wxString() : wxString("\n")) + wxString::Format(U("Let op: %s ligt %.1f km van het vaarwegennet; de dichtstbijzijnde vaarweg is gebruikt."),
                                    dv > dn ? U("het startpunt") : U("het eindpunt"), std::max(dv, dn));
  // naam: de plek, anders de vaarweg (deel na de komma: "…, Neder-Rijn" -> "Neder-Rijn")
  auto vaarweg = [](wxString v) {
    if (v.Contains(",")) v = v.AfterLast(',').Strip(wxString::both);
    return v;
  };
  const wxArrayString& vw = r.routes[0].vaarwegen;
  wxString a = m_paneel ? m_paneel->VanNaam() : wxString();
  wxString b = m_paneel ? m_paneel->NaarNaam() : wxString();
  if (a.IsEmpty()) a = vw.IsEmpty() ? wxString("Start") : vaarweg(vw[0]);
  if (b.IsEmpty()) b = vw.IsEmpty() ? wxString("Eind") : vaarweg(vw.Last());
  r.naam = a + U(" → ") + b;
  if (m_paneel) m_paneel->LosVanReis();  // eerst loskoppelen: de oude routes verdwijnen
  m_reis = r;
  m_reis_geladen = true;
  m_geselecteerd = -1;
  if (m_paneel) m_paneel->ToonReis(&m_reis);
  LigplekkenLangsRoute();
  Herteken();
  return waarschuwing;
}

void VaarroutePi::SetCursorLatLon(double lat, double lon) {
  m_cursor_lat = lat;
  m_cursor_lon = lon;
}

void VaarroutePi::OnContextMenuItemCallback(int id) {
  if (!m_paneel) return;
  if (id == m_menu_plek) {
    wxString naam;
    BewaarPlek(m_cursor_lat, m_cursor_lon, &naam);
    return;
  }
  int soort = id == m_menu_start ? 0 : id == m_menu_via ? 1 : id == m_menu_eind ? 2 : -1;
  if (soort < 0) return;
  ToonPaneel(true);
  m_paneel->ZetPlanPunt(soort, m_cursor_lat, m_cursor_lon);
  Herteken();
}

bool VaarroutePi::PaneelZichtbaar() const {
  wxAuiManager* aui = GetFrameAuiManager();
  return m_paneel && (!aui || aui->GetPane(m_paneel).IsShown());
}

// Klik op een bolletje op de kaart: selecteer het object in de lijst.
// De klik wordt niet opgeslokt, zodat OpenCPN hem ook gewoon verwerkt.
void VaarroutePi::KiesOpKaart(int soort) {
  m_kiezen = soort;
  if (wxWindow* c = GetOCPNCanvasWindow()) c->SetCursor(wxCursor(wxCURSOR_CROSS));
  Herteken();
}

void VaarroutePi::WisReis() {
  if (m_paneel) m_paneel->LosVanReis();  // eerst loskoppelen: de oude routes verdwijnen
  m_reis = Reis();
  m_reis_geladen = false;
  m_geselecteerd = -1;
  if (m_paneel) m_paneel->ToonReis(nullptr);
  Herteken();
}

void VaarroutePi::StopKiezen() {
  if (m_kiezen < 0) return;
  m_kiezen = -1;
  m_kies_knop = false;
  if (wxWindow* c = GetOCPNCanvasWindow()) c->SetCursor(wxCursor(wxCURSOR_ARROW));
  Herteken();
}

bool VaarroutePi::KeyboardEventHook(wxKeyEvent& ev) {
  if (m_kiezen < 0 || ev.GetKeyCode() != WXK_ESCAPE) return false;
  StopKiezen();
  if (m_paneel) m_paneel->EindeKiezen();
  return true;
}

bool VaarroutePi::MouseEventHook(wxMouseEvent& ev) {
  if (m_kiezen >= 0) {
    // Kiezen op de kaart: richtkruis houden, de klik zelf afhandelen.
    // Scrollen (zoomen) laten we aan OpenCPN.
    if (ev.GetEventType() == wxEVT_MOUSEWHEEL) return false;
    wxWindow* c = dynamic_cast<wxWindow*>(ev.GetEventObject());
    if (!c) c = GetOCPNCanvasWindow();
    if (c) c->SetCursor(wxCursor(wxCURSOR_CROSS));
    if (ev.RightDown()) {
      StopKiezen();
      if (m_paneel) m_paneel->EindeKiezen();
      return true;
    }
    // Slepen verschuift de kaart zoals altijd; alleen een klik (indrukken en
    // loslaten op bijna dezelfde plek) zet het punt.
    if (ev.LeftDown()) {
      m_kies_neer = ev.GetPosition();
      m_kies_knop = true;
      return false;
    }
    if (ev.Dragging()) return false;
    if (ev.LeftUp()) {
      wxPoint q = ev.GetPosition();
      bool klik = m_kies_knop && std::abs(q.x - m_kies_neer.x) <= 4 &&
                  std::abs(q.y - m_kies_neer.y) <= 4;
      m_kies_knop = false;
      if (!klik) return false;  // einde van het slepen: aan OpenCPN
      int ci = GetCanvasIndexUnderMouse();
      if (ci < 0 || ci > 1 || !m_vp_ok[ci]) return true;
      double lat, lon;
      GetCanvasLLPix(&m_vp[ci], ev.GetPosition(), &lat, &lon);
      int soort = m_kiezen;
      StopKiezen();
      if (m_paneel) {
        m_paneel->EindeKiezen();
        m_paneel->ZetPlanPunt(soort, lat, lon);
      }
      Herteken();
    }
    return true;
  }
  if (ev.LeftDown()) {
    m_muis_neer = ev.GetPosition();
    return false;
  }
  if (!ev.LeftUp()) return false;
  wxPoint p = ev.GetPosition();
  if (std::abs(p.x - m_muis_neer.x) > 4 || std::abs(p.y - m_muis_neer.y) > 4)
    return false;  // dat was slepen
  int ci = GetCanvasIndexUnderMouse();
  if (ci < 0 || ci > 1 || !m_vp_ok[ci]) return false;
  // een LVBHB-ligplek aangeklikt: het venster met de plek
  auto ligplek = [&]() {
    long id = LigplekBij(p, ci);
    if (id <= 0) return false;
    ToonLigplek(id);
    return true;
  };
  if (!m_reis_geladen || !PaneelZichtbaar()) {
    ligplek();
    return false;
  }
  int ri = m_paneel->GekozenRoute();
  if (ri < 0 || ri >= (int)m_reis.routes.size()) {
    ligplek();
    return false;
  }
  const Route& r = m_reis.routes[ri];
  int beste = -1;
  double beste_d = 12 * 12;  // binnen 12 beeldpunten
  for (int i = 0; i < (int)r.objecten.size(); i++) {
    const Object& o = r.objecten[i];
    if (!m_paneel->Toont(o)) continue;
    wxPoint q;
    GetCanvasPixLL(&m_vp[ci], &q, o.lat, o.lon);
    double d = (double)(q.x - p.x) * (q.x - p.x) + (double)(q.y - p.y) * (q.y - p.y);
    if (d < beste_d) {
      beste_d = d;
      beste = i;
    }
  }
  if (beste < 0) {
    if (ligplek()) return false;
    int s = SectorBij(p, ci);
    if (s < 0) return false;
    m_geselecteerd = -1;
    m_paneel->SelecteerSector(s);
    Herteken();
    return false;
  }
  m_geselecteerd = beste;
  m_paneel->SelecteerObject(beste);
  Herteken();
  return false;
}

// De vorm van de route als GPX-bestand, om te delen of elders te gebruiken.
void VaarroutePi::ExporteerGPX(int ri) {
  if (!m_reis_geladen || ri < 0 || ri >= (int)m_reis.routes.size()) return;
  const Route& r = m_reis.routes[ri];
  wxString naam = m_reis.naam + wxString::Format(" route %c", char('A' + ri));
  wxString bestand = naam;
  for (auto c : wxString(U("–/\\:*?\"<>|"))) bestand.Replace(wxString(c), "-");
  wxFileDialog dlg(GetOCPNCanvasWindow(), "Route exporteren", "", bestand + ".gpx",
                   "GPX-bestanden (*.gpx)|*.gpx", wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
  if (dlg.ShowModal() != wxID_OK) return;
  auto xml = [](wxString t) {
    t.Replace("&", "&amp;");
    t.Replace("<", "&lt;");
    t.Replace(">", "&gt;");
    return t;
  };
  wxString g = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<gpx version=\"1.1\" creator=\"Vaarroute plugin\" "
               "xmlns=\"http://www.topografix.com/GPX/1/1\">\n<rte>\n<name>" + xml(naam) + "</name>\n";
  for (const auto& ll : r.lijn)
    g += "<rtept lat=\"" + wxString::FromCDouble(ll.first, 6) + "\" lon=\"" +
         wxString::FromCDouble(ll.second, 6) + "\"/>\n";
  g += "</rte>\n</gpx>\n";
  wxFFile f(dlg.GetPath(), "wb");
  if (!f.IsOpened() || !f.Write(g, wxConvUTF8))
    wxMessageBox("Het bestand kon niet worden geschreven.", "Vaarroute", wxOK | wxICON_WARNING);
}

bool VaarroutePi::RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp, int canvas_ix,
                                           int priority) {
  if (priority != OVERLAY_LEGACY) return false;
  piDC pdc(dc);
  Teken(pdc, vp, canvas_ix);
  return true;
}

bool VaarroutePi::RenderGLOverlayMultiCanvas(wxGLContext* pcontext, PlugIn_ViewPort* vp,
                                             int canvas_ix, int priority) {
  if (priority != OVERLAY_LEGACY) return false;
  piDC pdc(pcontext);
  pdc.SetVP(vp);
  Teken(pdc, vp, canvas_ix);
  return true;
}

// Start (groen), via (blauw) en eind (rood) van de planning.
void VaarroutePi::TekenPlanpunten(piDC& dc, PlugIn_ViewPort* vp) {
  if (!m_paneel->PlanblokOpen()) return;
  for (const auto& [soort, ll] : m_paneel->PlanPunten()) {
    wxPoint p;
    GetCanvasPixLL(vp, &p, ll.lat, ll.lon);
    wxColour kleur = soort == 0 ? wxColour(59, 109, 17) : soort == 1 ? wxColour(24, 95, 165)
                                                                     : wxColour(163, 45, 45);
    dc.SetPen(wxPen(*wxWHITE, 2));
    dc.SetBrush(wxBrush(kleur));
    dc.DrawRectangle(p.x - 7, p.y - 7, 14, 14);
  }
}

void VaarroutePi::Teken(piDC& dc, PlugIn_ViewPort* vp, int canvas_ix) {
  if (canvas_ix >= 0 && canvas_ix < 2) {
    m_vp[canvas_ix] = *vp;
    m_vp_ok[canvas_ix] = true;
  }
  if (canvas_ix <= 0) m_schaal = vp->view_scale_ppm;
  if (!m_paneel) return;
  TekenLvbhb(dc, vp);
  TekenPlekken(dc, vp);
  TekenKiesHint(dc, vp);
  wxAuiManager* aui = GetFrameAuiManager();
  if (aui && !aui->GetPane(m_paneel).IsShown()) return;  // alleen tekenen als paneel open is
  int ri = m_paneel->GekozenRoute();
  if (!m_reis_geladen || ri < 0 || ri >= (int)m_reis.routes.size()) {
    TekenPlanpunten(dc, vp);
    return;
  }
  const Route& r = m_reis.routes[ri];

  // routelijnen: de andere routes dun, de gekozen route dik
  auto lijn = [&](const Route& ro, int dikte, const wxColour& kleur) {
    if (ro.lijn.size() < 2) return;
    dc.SetPen(wxPen(kleur, dikte, wxPENSTYLE_SOLID));
    Polylijn(dc, vp, ro.lijn);
  };
  for (int k = 0; k < (int)m_reis.routes.size(); k++)
    if (k != ri) lijn(m_reis.routes[k], 2, wxColour(170, 165, 225));
  TekenSectoren(dc, vp, r, false);  // blauwe band onder de routelijn
  if (r.Mogelijk() || r.vast_km < 0) {
    lijn(r, 4, r.Mogelijk() ? wxColour(127, 119, 221) : wxColour(226, 75, 74));
  } else {
    // past niet: tot het punt waar hij vastloopt gewoon, daarna rood
    auto stuk = [&](double a, double b, int dikte, const wxColour& kleur) {
      std::vector<std::pair<double, double>> lls;
      lls.push_back(r.PuntOpKm(a));
      for (const auto& ll : r.Stuk(a, b)) lls.push_back(ll);
      lls.push_back(r.PuntOpKm(b));
      dc.SetPen(wxPen(kleur, dikte, wxPENSTYLE_SOLID));
      Polylijn(dc, vp, lls);
    };
    double eind = r.lijn_km.empty() ? r.km : r.lijn_km.back();
    stuk(0, r.vast_km, 4, wxColour(127, 119, 221));
    stuk(r.vast_km, eind, 3, wxColour(226, 75, 74));
  }

  // objecten
  int eerst = m_paneel->Eerstvolgend();
  double km = m_paneel->PositieKm();
  for (int i = 0; i < (int)r.objecten.size(); i++) {
    const Object& o = r.objecten[i];
    if (!m_paneel->Toont(o)) continue;
    wxPoint p;
    GetCanvasPixLL(vp, &p, o.lat, o.lon);
    if (p.x < -20 || p.y < -20 || p.x > vp->pix_width + 20 || p.y > vp->pix_height + 20)
      continue;
    wxColour kleur = o.status == "kruip" ? KLEUR_KRUIP
                     : o.laag == 1 ? KLEUR_ACTIE
                     : o.laag == 2 ? KLEUR_WETEN
                     : (o.status != "vrij" || o.soort == "sluis") ? KLEUR_OBJECT
                                                                  : wxColour(150, 150, 150);
    if (o.km < km) kleur = wxColour(190, 190, 190);
    dc.SetPen(wxPen(*wxWHITE, 2));
    dc.SetBrush(wxBrush(kleur));
    dc.DrawCircle(p.x, p.y, o.laag ? 7 : 6);
    if (i == eerst || i == m_geselecteerd) {
      dc.SetBrush(*wxTRANSPARENT_BRUSH);
      dc.SetPen(wxPen(i == eerst ? wxColour(24, 95, 165) : wxColour(83, 74, 183), 3));
      dc.DrawCircle(p.x, p.y, 13);
    }
  }
  TekenSectoren(dc, vp, r, true);  // labels "VHF 4" bovenop
  TekenPlanpunten(dc, vp);
}

// Hulptekst bovenaan de kaart zolang er op de kaart gekozen wordt.
void VaarroutePi::TekenKiesHint(piDC& dc, PlugIn_ViewPort* vp) {
  if (m_kiezen < 0) return;
  static const char* T[3] = {"startpunt", "via-punt", "eindpunt"};
  wxString t = U("Klik op de kaart voor het ") + U(T[m_kiezen]) + U(" · Esc om te stoppen");
  wxFont f(wxFontInfo(10).Family(wxFONTFAMILY_SWISS));
  dc.SetFont(f);
  wxCoord w, h;
  dc.GetTextExtent(t, &w, &h);
  int x = (vp->pix_width - w) / 2 - 12, y = 12;
  dc.SetPen(wxPen(wxColour(200, 170, 80), 1));
  dc.SetBrush(wxBrush(wxColour(255, 244, 214)));
  dc.DrawRoundedRectangle(x, y, w + 24, h + 14, 6);
  dc.SetTextForeground(wxColour(90, 66, 0));
  dc.DrawText(t, x + 12, y + 7);
}

// Marifoonsectoren: een blauwe band langs de route, afwisselend donker en licht
// zodat aansluitende sectoren te onderscheiden zijn; bij het begin een label.
void VaarroutePi::TekenSectoren(piDC& dc, PlugIn_ViewPort* vp, const Route& r, bool labels) {
  int gekozen = m_paneel ? m_paneel->GekozenSector() : -1;
  for (int s = 0; s < (int)r.marifoon.size(); s++) {
    const Sector& sec = r.marifoon[s];
    if (!labels) {
      auto stuk = r.Stuk(sec.van_km, sec.tot_km);
      if (stuk.size() < 2) continue;
      wxColour kleur = s == gekozen ? wxColour(0, 120, 215)
                       : s % 2    ? wxColour(120, 172, 222)
                                  : wxColour(24, 95, 165);
      dc.SetPen(wxPen(kleur, s == gekozen ? 16 : 11, wxPENSTYLE_SOLID));
      Polylijn(dc, vp, stuk);
      continue;
    }
    auto ll = r.PuntOpKm(sec.van_km);
    wxPoint p;
    GetCanvasPixLL(vp, &p, ll.first, ll.second);
    if (p.x < -60 || p.y < -60 || p.x > vp->pix_width + 60 || p.y > vp->pix_height + 60)
      continue;
    wxFont klein(wxFontInfo(8).Family(wxFONTFAMILY_SWISS));
    wxFont groot(wxFontInfo(11).Family(wxFONTFAMILY_SWISS).Bold());
    wxCoord w1, h1, w2, h2;
    dc.SetFont(klein);
    dc.GetTextExtent("VHF", &w1, &h1);
    dc.SetFont(groot);
    dc.GetTextExtent(sec.kanaal, &w2, &h2);
    int w = std::max(w1, w2) + 10, h = h1 + h2 + 4;
    int x = p.x + 10, y = p.y - h - 10;  // rechtsboven het beginpunt
    wxColour blauw = s == gekozen ? wxColour(0, 120, 215) : wxColour(24, 95, 165);
    dc.SetPen(wxPen(blauw, 2));
    dc.DrawLine(p.x, p.y, x, y + h);
    dc.SetBrush(*wxWHITE_BRUSH);
    dc.DrawRectangle(x, y, w, h);
    dc.SetTextForeground(blauw);
    dc.SetFont(klein);
    dc.DrawText("VHF", x + (w - w1) / 2, y + 2);
    dc.SetFont(groot);
    dc.DrawText(sec.kanaal, x + (w - w2) / 2, y + 2 + h1);
  }
}

int VaarroutePi::SectorBij(const wxPoint& p, int ci) const {
  if (!m_paneel || !m_reis_geladen) return -1;
  int ri = m_paneel->GekozenRoute();
  if (ri < 0 || ri >= (int)m_reis.routes.size()) return -1;
  const Route& r = m_reis.routes[ri];
  PlugIn_ViewPort vp = m_vp[ci];
  for (int s = 0; s < (int)r.marifoon.size(); s++) {
    auto stuk = r.Stuk(r.marifoon[s].van_km, r.marifoon[s].tot_km);
    wxPoint a;
    for (size_t i = 0; i < stuk.size(); i++) {
      wxPoint b;
      GetCanvasPixLL(&vp, &b, stuk[i].first, stuk[i].second);
      if (i) {
        double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        double t = l2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
        t = std::max(0.0, std::min(1.0, t));
        double ex = a.x + t * dx - p.x, ey = a.y + t * dy - p.y;
        if (ex * ex + ey * ey < 8 * 8) return s;
      }
      a = b;
    }
  }
  return -1;
}

// Eigen plekken: een gekleurd vierkantje met letter; de naam bij inzoomen.
void VaarroutePi::TekenPlekken(piDC& dc, PlugIn_ViewPort* vp) {
  if (!m_plekken || !m_plekken->OpKaart()) return;
  bool namen = vp->view_scale_ppm > 0.02;  // ongeveer 1 km = 20 beeldpunten of meer
  wxFont letter(wxFontInfo(8).Family(wxFONTFAMILY_SWISS).Bold());
  wxFont naam(wxFontInfo(8).Family(wxFONTFAMILY_SWISS));
  for (const auto& pl : m_plekken->Alle()) {
    wxPoint p;
    GetCanvasPixLL(vp, &p, pl.lat, pl.lon);
    if (p.x < -100 || p.y < -20 || p.x > vp->pix_width + 20 || p.y > vp->pix_height + 20)
      continue;
    dc.SetPen(wxPen(*wxWHITE, 2));
    dc.SetBrush(wxBrush(Plekken::Kleur(pl.soort)));
    dc.DrawRoundedRectangle(p.x - 8, p.y - 8, 16, 16, 3);
    wxString l = Plekken::Letter(pl.soort);
    wxCoord w, h;
    if (!l.IsEmpty()) {
      dc.SetFont(letter);
      dc.GetTextExtent(l, &w, &h);
      dc.SetTextForeground(*wxWHITE);
      dc.DrawText(l, p.x - w / 2, p.y - h / 2);
    }
    if (namen) {
      dc.SetFont(naam);
      dc.GetTextExtent(pl.naam, &w, &h);
      dc.SetPen(*wxTRANSPARENT_PEN);
      dc.SetBrush(wxBrush(wxColour(255, 255, 255)));
      dc.DrawRectangle(p.x + 11, p.y - h / 2 - 1, w + 4, h + 2);
      dc.SetTextForeground(wxColour(40, 40, 40));
      dc.DrawText(pl.naam, p.x + 13, p.y - h / 2);
    }
  }
}

// ---------------------------------------------------------------------------
// LVBHB-ligplekken

void VaarroutePi::ZetLvbhbOpKaart(bool aan) {
  if (!m_lvbhb) return;
  m_lvbhb->ZetOpKaart(aan);
  if (aan) m_lvbhb->Controleer(false);
  Herteken();
}

void VaarroutePi::ZetPlaatsenOpKaart(bool aan) {
  if (!m_plekken) return;
  m_plekken->ZetOpKaart(aan);
  m_plekken->Bewaar();
  Herteken();
}

void VaarroutePi::LvbhbBijwerken() {
  if (m_lvbhb) m_lvbhb->Controleer(true);
}

void VaarroutePi::ToonLigplek(long id) {
  if (!m_lvbhb) return;
  wxWindow* ouder = m_paneel && PaneelZichtbaar() ? (wxWindow*)m_paneel : GetOCPNCanvasWindow();
  LigplekVenster::Toon(
      ouder, m_lvbhb.get(), id, m_schip.diepgang, m_schip.naam,
      [this](int soort, const Ligplek& l) {
        if (!m_paneel) return;
        if (!PaneelZichtbaar()) ToonPaneel(true);
        m_paneel->ZetPlanPunt(soort, l.lat, l.lon, l.naam);
      },
      [this](const Ligplek& l) {
        if (!m_plekken) return;
        Plek p;
        p.naam = l.naam;
        p.lat = l.lat;
        p.lon = l.lon;
        p.soort = "ligplaats";
        p.notitie = l.beschrijving.Left(400);
        if (!BewerkPlek(m_paneel ? (wxWindow*)m_paneel : GetOCPNCanvasWindow(), &p, true)) return;
        int i = m_plekken->Voeg(p);
        m_plekken->Gebruikt(i);
        if (!m_plekken->Bewaar())
          wxMessageBox("De plaats kon niet worden bewaard.", "Vaarroute", wxOK | wxICON_WARNING);
        Herteken();
      });
}

long VaarroutePi::LigplekBij(const wxPoint& p, int ci) const {
  if (!m_lvbhb || !m_lvbhb->OpKaart() || ci < 0 || ci > 1 || !m_vp_ok[ci]) return 0;
  PlugIn_ViewPort vp = m_vp[ci];
  if (vp.view_scale_ppm < 0.003) return 0;  // zo ver uitgezoomd worden ze niet getekend
  long beste = 0;
  double beste_d = 11 * 11;
  for (const auto& l : m_lvbhb->Alle()) {
    wxPoint q;
    GetCanvasPixLL(&vp, &q, l.lat, l.lon);
    double d = (double)(q.x - p.x) * (q.x - p.x) + (double)(q.y - p.y) * (q.y - p.y);
    if (d < beste_d) {
      beste_d = d;
      beste = l.id;
    }
  }
  return beste;
}

// kleur en letter per LVBHB-categorie (op naam, de ids kunnen veranderen)
void LvbhbSymbool(const wxString& cat, wxColour* kleur, wxString* letter) {
  wxString c = cat.Lower();
  struct {
    const char* sleutel;
    wxColour k;
    const char* l;
  } T[] = {{"anker", wxColour(40, 60, 110), "A"},       {"wacht", wxColour(120, 120, 120), "W"},
           {"wilde", wxColour(150, 110, 40), "w"},      {"kop op", wxColour(196, 150, 60), "K"},
           {"marrekrite", wxColour(46, 125, 50), "M"},  {"landelijk", wxColour(46, 125, 50), "M"},
           {"loswal", wxColour(110, 80, 60), "L"},      {"vlucht", wxColour(200, 60, 50), "V"},
           {"carrousel", wxColour(31, 143, 138), "C"},  {"erfgoed", wxColour(120, 60, 140), "E"},
           {"museum", wxColour(120, 60, 140), "E"},     {"werf", wxColour(120, 60, 140), "E"},
           {"bunker", wxColour(60, 60, 60), "D"},       {"bijzonder", wxColour(214, 120, 30), "!"},
           {"prive", wxColour(150, 150, 150), "P"},     {"commerci", wxColour(90, 90, 160), "H"},
           {"haven", wxColour(31, 95, 163), "H"}};
  for (const auto& t : T)
    if (c.Contains(t.sleutel)) {
      *kleur = t.k;
      *letter = t.l;
      return;
    }
  *kleur = wxColour(31, 95, 163);
  *letter = "L";
}

void VaarroutePi::TekenLvbhb(piDC& dc, PlugIn_ViewPort* vp) {
  if (!m_lvbhb || !m_lvbhb->OpKaart() || m_lvbhb->Alle().empty()) return;
  if (vp->view_scale_ppm < 0.003) return;  // heel Nederland in beeld: te druk
  bool iconen = vp->view_scale_ppm > 0.008;
  bool namen = vp->view_scale_ppm > 0.05;
  int maat = m_paneel ? m_paneel->FromDIP(18) : 18;
  wxFont naam(wxFontInfo(8).Family(wxFONTFAMILY_SWISS));
  wxFont vet(wxFontInfo(8).Family(wxFONTFAMILY_SWISS).Bold());
  for (const auto& l : m_lvbhb->Alle()) {
    wxPoint p;
    GetCanvasPixLL(vp, &p, l.lat, l.lon);
    if (p.x < -100 || p.y < -20 || p.x > vp->pix_width + 20 || p.y > vp->pix_height + 20)
      continue;
    // eigen symbool (rondje met letter) in plaats van het plaatje van de site:
    // een bitmap tekenen in OpenGL-stand gaf een groen scherm (23-12-2026)
    wxColour kleur;
    wxString letter;
    LvbhbSymbool(m_lvbhb->CategorieNaam(l.cat), &kleur, &letter);
    dc.SetPen(wxPen(*wxWHITE, iconen ? 2 : 1));
    dc.SetBrush(wxBrush(kleur));
    int r = iconen ? maat / 2 : 4;
    dc.DrawCircle(p.x, p.y, r);
    if (iconen) {
      dc.SetFont(vet);
      wxCoord lw, lh;
      dc.GetTextExtent(letter, &lw, &lh);
      dc.SetTextForeground(*wxWHITE);
      dc.DrawText(letter, p.x - lw / 2, p.y - lh / 2);
    }
    if (namen) {
      dc.SetFont(naam);
      wxCoord w, h;
      dc.GetTextExtent(l.naam, &w, &h);
      int x = p.x + maat / 2 + 3, y = p.y - h / 2;
      dc.SetPen(*wxTRANSPARENT_PEN);
      dc.SetBrush(wxBrush(wxColour(255, 255, 255, 200)));
      dc.DrawRectangle(x - 2, y - 1, w + 4, h + 2);
      dc.SetTextForeground(wxColour(30, 50, 80));
      dc.DrawText(l.naam, x, y);
    }
  }
}

void VaarroutePi::LigplekkenLangsRoute() {
  if (!m_lvbhb || !m_reis_geladen || m_reis.routes.empty()) return;
  int ri = m_paneel ? m_paneel->GekozenRoute() : 0;
  if (ri < 0 || ri >= (int)m_reis.routes.size()) ri = 0;
  const Route& r = m_reis.routes[ri];
  if (r.lijn.size() < 2) return;
  double la0 = 90, la1 = -90, lo0 = 180, lo1 = -180;
  for (const auto& ll : r.lijn) {
    la0 = std::min(la0, ll.first);
    la1 = std::max(la1, ll.first);
    lo0 = std::min(lo0, ll.second);
    lo1 = std::max(lo1, ll.second);
  }
  for (const auto& l : m_lvbhb->Alle()) {
    if (l.lat < la0 - 0.01 || l.lat > la1 + 0.01 || l.lon < lo0 - 0.015 || l.lon > lo1 + 0.015)
      continue;
    double d = 99;
    r.KmLangsRoute(l.lat, l.lon, &d);
    if (d < 0.5) m_lvbhb->VraagDetails(l.id, false);
  }
}
