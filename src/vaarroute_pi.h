// Vaarroute plugin voor OpenCPN: routeplanner voor de Nederlandse binnenwateren.
// License: GPLv3+
#pragma once

#include <wx/wx.h>
#include <wx/glcanvas.h>

#include "config.h"
#include "ocpn_plugin.h"
#include "reis.h"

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

private:
  void Teken(piDC& dc, PlugIn_ViewPort* vp, int canvas_ix);
  bool PaneelZichtbaar() const;
  void ToonPaneel(bool tonen);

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
  Gegevens* m_gegevens = nullptr;
  wxTimer m_start_timer;
};
