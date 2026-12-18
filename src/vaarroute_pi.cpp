// Vaarroute plugin voor OpenCPN: routeplanner voor de Nederlandse binnenwateren.
// License: GPLv3+
#include "vaarroute_pi.h"

#include <cmath>
#include <string>

#include <wx/aui/aui.h>
#include <wx/fileconf.h>
#include <wx/ffile.h>
#include <wx/filename.h>

#include "gegevens.h"
#include "icoon.h"
#include "pidc.h"
#include "routepaneel.h"

#define U(s) wxString::FromUTF8(s)

extern "C" DECL_EXP opencpn_plugin* create_pi(void* ppimgr) { return new VaarroutePi(ppimgr); }
extern "C" DECL_EXP void destroy_pi(opencpn_plugin* p) { delete p; }

namespace {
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

  // laatst gebruikte reis, anders de voorbeeldreis
  wxString pad;
  wxFileConfig* conf = GetOCPNConfigObject();
  if (conf) {
    conf->SetPath("/PlugIns/Vaarroute");
    conf->Read("Reis", &pad, "");
  }
  if (pad.IsEmpty() || !wxFileExists(pad))
    pad = map + wxFileName::GetPathSeparator() + "voorbeeldreis.json";
  LaadReis(pad, false);

  // vaarweggegevens: kort na het starten controleren (hooguit 1x per dag)
  wxString prive = *GetpPrivateApplicationDataLocation();
  wxFileName dm(prive, "");
  dm.AppendDir("plugins");
  dm.AppendDir("vaarroute_pi");
  dm.AppendDir("fis");
  m_gegevens = new Gegevens(dm.GetPath());
  m_gegevens->melding = [this](const wxString& tekst, bool klaar, bool) {
    if (m_paneel) m_paneel->ZetGegevensStatus(tekst, !klaar);
  };
  if (m_paneel) {
    wxDateTime t = m_gegevens->LaatsteControle();
    m_paneel->ZetGegevensStatus(t.IsValid() ? U("Vaarweggegevens aanwezig")
                                            : U("Nog geen vaarweggegevens"),
                                false);
  }
  m_start_timer.SetOwner(this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) {
    if (m_gegevens) m_gegevens->Controleer(false);
  }, m_start_timer.GetId());
  m_start_timer.StartOnce(15000);

  return WANTS_OVERLAY_CALLBACK | WANTS_OPENGL_OVERLAY_CALLBACK | INSTALLS_TOOLBAR_TOOL |
         WANTS_NMEA_EVENTS | USES_AUI_MANAGER | WANTS_CONFIG | WANTS_MOUSE_EVENTS;
}

bool VaarroutePi::DeInit() {
  m_start_timer.Stop();
  if (m_gegevens) {
    m_gegevens->melding = nullptr;
    delete m_gegevens;
    m_gegevens = nullptr;
  }
  wxAuiManager* aui = GetFrameAuiManager();
  if (m_paneel) {
    if (aui) {
      aui->DetachPane(m_paneel);
      aui->Update();
    }
    m_paneel->Destroy();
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
  if (m_gegevens) m_gegevens->Controleer(true);
}

bool VaarroutePi::PaneelZichtbaar() const {
  wxAuiManager* aui = GetFrameAuiManager();
  return m_paneel && (!aui || aui->GetPane(m_paneel).IsShown());
}

// Klik op een bolletje op de kaart: selecteer het object in de lijst.
// De klik wordt niet opgeslokt, zodat OpenCPN hem ook gewoon verwerkt.
bool VaarroutePi::MouseEventHook(wxMouseEvent& ev) {
  if (ev.LeftDown()) {
    m_muis_neer = ev.GetPosition();
    return false;
  }
  if (!ev.LeftUp() || !m_reis_geladen || !PaneelZichtbaar()) return false;
  wxPoint p = ev.GetPosition();
  if (std::abs(p.x - m_muis_neer.x) > 4 || std::abs(p.y - m_muis_neer.y) > 4)
    return false;  // dat was slepen
  int ci = GetCanvasIndexUnderMouse();
  if (ci < 0 || ci > 1 || !m_vp_ok[ci]) return false;
  int ri = m_paneel->GekozenRoute();
  if (ri < 0 || ri >= (int)m_reis.routes.size()) return false;
  const Route& r = m_reis.routes[ri];
  bool filter = m_paneel->FilterAan();
  int beste = -1;
  double beste_d = 12 * 12;  // binnen 12 beeldpunten
  for (int i = 0; i < (int)r.objecten.size(); i++) {
    const Object& o = r.objecten[i];
    if (filter && !o.VraagtAandacht()) continue;
    wxPoint q;
    GetCanvasPixLL(&m_vp[ci], &q, o.lat, o.lon);
    double d = (double)(q.x - p.x) * (q.x - p.x) + (double)(q.y - p.y) * (q.y - p.y);
    if (d < beste_d) {
      beste_d = d;
      beste = i;
    }
  }
  if (beste < 0) return false;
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

void VaarroutePi::Teken(piDC& dc, PlugIn_ViewPort* vp, int canvas_ix) {
  if (canvas_ix >= 0 && canvas_ix < 2) {
    m_vp[canvas_ix] = *vp;
    m_vp_ok[canvas_ix] = true;
  }
  if (canvas_ix <= 0) m_schaal = vp->view_scale_ppm;
  if (!m_reis_geladen || !m_paneel) return;
  wxAuiManager* aui = GetFrameAuiManager();
  if (aui && !aui->GetPane(m_paneel).IsShown()) return;  // alleen tekenen als paneel open is
  int ri = m_paneel->GekozenRoute();
  if (ri < 0 || ri >= (int)m_reis.routes.size()) return;
  const Route& r = m_reis.routes[ri];

  // routelijn
  std::vector<wxPoint> pts;
  pts.reserve(r.lijn.size());
  for (const auto& ll : r.lijn) {
    wxPoint p;
    GetCanvasPixLL(vp, &p, ll.first, ll.second);
    pts.push_back(p);
  }
  if (pts.size() > 1) {
    wxColour kleur = r.Mogelijk() ? wxColour(127, 119, 221) : wxColour(226, 75, 74);
    dc.SetPen(wxPen(kleur, 4, wxPENSTYLE_SOLID));
    dc.DrawLines((int)pts.size(), pts.data());
  }

  // objecten
  bool filter = m_paneel->FilterAan();
  int eerst = m_paneel->Eerstvolgend();
  double km = m_paneel->PositieKm();
  for (int i = 0; i < (int)r.objecten.size(); i++) {
    const Object& o = r.objecten[i];
    if (filter && !o.VraagtAandacht()) continue;
    wxPoint p;
    GetCanvasPixLL(vp, &p, o.lat, o.lon);
    if (p.x < -20 || p.y < -20 || p.x > vp->pix_width + 20 || p.y > vp->pix_height + 20)
      continue;
    wxColour kleur = o.laag == 1 ? wxColour(226, 75, 74)
                     : o.laag == 2 ? wxColour(239, 159, 39)
                     : (o.status != "vrij" || o.soort == "sluis") ? wxColour(127, 119, 221)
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
}
