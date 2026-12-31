// Vaarroute plugin voor OpenCPN: routeplanner voor de Nederlandse binnenwateren.
// License: GPLv3+
#pragma once

#include <wx/wx.h>
#include <wx/glcanvas.h>

#include "config.h"
#include "ocpn_plugin.h"
#include <memory>
#include <thread>

#include "netwerk.h"
#include "reis.h"
#include "plekken.h"
#include "reizen.h"
#include "lvbhb.h"
#include "nts.h"
#include "nts_ophalen.h"
#include "euris.h"

class RoutePaneel;
class Gegevens;
class piDC;

class VaarroutePi : public opencpn_plugin_118, public wxEvtHandler {
public:
  explicit VaarroutePi(void* ppimgr);
  ~VaarroutePi() override = default;

  int Init() override;
  bool DeInit() override;

  int GetAPIVersionMajor() override;
  int GetAPIVersionMinor() override;
  int GetPlugInVersionMajor() override;
  int GetPlugInVersionMinor() override;
  int GetPlugInVersionPatch() override;
  int GetPlugInVersionPost() override;
  const char* GetPlugInVersionPre() override;
  const char* GetPlugInVersionBuild() override;

  wxBitmap* GetPlugInBitmap() override;
  wxString GetCommonName() override;
  wxString GetShortDescription() override;
  wxString GetLongDescription() override;

  int GetToolbarToolCount() override { return 1; }
  void OnToolbarToolCallback(int id) override;
  void UpdateAuiStatus() override;
  void SetPositionFixEx(PlugIn_Position_Fix_Ex& pfix) override;
  void SetCursorLatLon(double lat, double lon) override;
  void OnContextMenuItemCallback(int id) override;
  bool MouseEventHook(wxMouseEvent& event) override;

  using opencpn_plugin_118::RenderGLOverlayMultiCanvas;
  using opencpn_plugin_118::RenderOverlayMultiCanvas;
  bool RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp, int canvas_ix,
                                int priority) override;
  bool RenderGLOverlayMultiCanvas(wxGLContext* pcontext, PlugIn_ViewPort* vp,
                                  int canvas_ix, int priority) override;

  // gebruikt door het paneel
  bool LaadReis(const wxString& pad, bool melden);
  void Herteken();
  void SpringNaar(double lat, double lon, int object_index);
  void ExporteerGPX(int route_index);
  void GegevensBijwerken();

  // plannen
  bool NetwerkKlaar() const { return m_netwerk && m_netwerk->Geladen(); }
  const Schip& HuidigSchip() const { return m_schip; }
  void BewerkSchip();
  bool MijnPositie(double* lat, double* lon) const;

  // plekken
  /// Venster met plekken om er een te kiezen; true als er een gekozen is.
  bool KiesPlek(const wxString& titel, Plek* uit);
  /// Nieuwe plek op deze positie; naam krijgt de gekozen naam.
  bool BewaarPlek(double lat, double lon, wxString* naam);
  void BeheerPlekken();
  // LVBHB-ligplekken
  Lvbhb* LvbhbLigplekken() { return m_lvbhb.get(); }
  bool LvbhbOpKaart() const { return m_lvbhb && m_lvbhb->OpKaart(); }
  void ZetLvbhbOpKaart(bool aan);
  /// Ook België, Duitsland en Frankrijk (EuRIS) in het vaarwegnet.
  bool Buitenland() const { return m_buitenland; }
  void ZetBuitenland(bool aan);
  bool PlaatsenOpKaart() const { return m_plekken && m_plekken->OpKaart(); }
  void ZetPlaatsenOpKaart(bool aan);
  void LvbhbBijwerken();
  void ToonLigplek(long id);
  Reizen* MijnReizen() { return m_reizen.get(); }
  /// Kiezen op de kaart: de volgende klik op de kaart wordt start (0), via (1) of eind (2).
  void KiesOpKaart(int soort);
  void StopKiezen();
  /// Schone lei: geen reis meer op de kaart en in het paneel.
  void WisReis();
  bool KeyboardEventHook(wxKeyEvent& event) override;
  wxArrayString Vaarwegnamen() const;
  /// Plan een reis en toon hem. Geeft een foutmelding terug, of leeg.
  wxString Plan(const LL& van, const LL& naar, const std::vector<LL>& via,
                const wxArrayString& via_vaarweg, const wxDateTime& start,
                const wxDateTime& eind);

private:
  void Teken(piDC& dc, PlugIn_ViewPort* vp, int canvas_ix);
  bool PaneelZichtbaar() const;
  void TekenPlanpunten(piDC& dc, PlugIn_ViewPort* vp);
  void TekenPlekken(piDC& dc, PlugIn_ViewPort* vp);
  void TekenLvbhb(piDC& dc, PlugIn_ViewPort* vp);
  /// LVBHB-ligplek binnen een paar beeldpunten van p, of 0.
  long LigplekBij(const wxPoint& p, int canvas) const;
  /// Details van de ligplekken langs de gekozen route alvast ophalen.
  void LigplekkenLangsRoute();
  void TekenKiesHint(piDC& dc, PlugIn_ViewPort* vp);
  void TekenSectoren(piDC& dc, PlugIn_ViewPort* vp, const Route& r, bool labels);
  /// Sector waarvan de band op de kaart binnen een paar beeldpunten van p ligt, of -1.
  int SectorBij(const wxPoint& p, int canvas) const;
  void ToonPaneel(bool tonen);
  void LaadNetwerk();
  void LeesSchip();
  void BewaarSchip();

  wxBitmap m_icoon;
  RoutePaneel* m_paneel = nullptr;
  int m_tool_id = -1;
  Reis m_reis;
  bool m_reis_geladen = false;
  double m_schaal = 0;
  int m_geselecteerd = -1;
  PlugIn_ViewPort m_vp[2];  // laatst getekende kaartbeeld per kaartvenster
  bool m_vp_ok[2] = {false, false};
  wxPoint m_muis_neer;
  wxPoint m_kies_neer;
  bool m_kies_knop = false;  // linkerknop ingedrukt tijdens kiezen op de kaart
  Gegevens* m_gegevens = nullptr;
  std::unique_ptr<Netwerk> m_netwerk;
  std::thread m_laad;
  bool m_laad_bezig = false;
  Schip m_schip;
  double m_cursor_lat = 0, m_cursor_lon = 0;
  double m_pos_lat = 0, m_pos_lon = 0;
  bool m_pos_ok = false;
  wxLongLong m_pos_tijd = 0;  // ms; een positie ouder dan een minuut telt niet
  int m_menu_start = -1, m_menu_via = -1, m_menu_eind = -1, m_menu_plek = -1;
  std::unique_ptr<Plekken> m_plekken;
  std::unique_ptr<Reizen> m_reizen;
  std::unique_ptr<Lvbhb> m_lvbhb;
  std::unique_ptr<NtsOphalen> m_nts_ophalen;
  std::unique_ptr<EurisOphalen> m_euris;
  bool m_buitenland = true;
  wxString BuitenlandStatus() const;
  std::unique_ptr<NtsBerichten> m_berichten;
  std::thread m_nts_lees;
  bool m_nts_lees_bezig = false;
  void LeesBerichten();
  wxString BerichtenStatus() const;
  int m_kiezen = -1;  // kiezen op de kaart: 0 start, 1 via, 2 eind
  wxTimer m_start_timer;
};
