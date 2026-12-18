// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#pragma once

#include <wx/wx.h>
#include <wx/treectrl.h>
#include <wx/imaglist.h>

#include "reis.h"

class VaarroutePi;

class RoutePaneel : public wxPanel {
public:
  RoutePaneel(wxWindow* ouder, VaarroutePi* plugin);
  ~RoutePaneel() override;

  void ToonReis(const Reis* reis);
  /// Nieuwe scheepspositie: km langs de route en snelheid (kn).
  void ZetPositie(double km, double sog_kn, bool op_route);

  int GekozenRoute() const { return m_route; }
  bool FilterAan() const { return m_filter->GetValue(); }
  /// Index van het eerstvolgende object (voor de kaart), of -1.
  int Eerstvolgend() const { return m_eerstvolgend; }
  double PositieKm() const { return m_km; }

private:
  void Bouw();
  void VulKop();
  wxTreeItemId VoegObjectToe(wxTreeItemId ouder, int index, const wxString& voor,
                             bool vet = false);
  wxString TijdTot(double km) const;
  void BewaarStand();
  /// Breek tekst af op de beschikbare breedte op een gegeven diepte in de boom.
  wxArrayString Afbreken(const wxString& tekst, int diepte, bool vet = false) const;
  wxString Inkorten(const wxString& tekst, int diepte, bool vet = false) const;
  int Beschikbaar(int diepte) const;
  void VoegRegelsToe(wxTreeItemId ouder, const wxString& tekst, int diepte);
  void OnGrootte(wxSizeEvent&);
  void OnTimer(wxTimerEvent&);

  void OnRoute(wxCommandEvent&);
  void OnFilter(wxCommandEvent&);
  void OnLaad(wxCommandEvent&);
  void OnNaarRoute(wxCommandEvent&);
  void OnSelectie(wxTreeEvent&);

  VaarroutePi* m_plugin;
  const Reis* m_reis = nullptr;
  int m_route = 0;
  double m_km = 0, m_sog = 0;
  bool m_op_route = false;
  int m_eerstvolgend = -1;
  int m_vorige_eerst = -2;
  wxLongLong m_laatst_gebouwd = 0;

  wxStaticText* m_titel;
  wxStaticText* m_info;
  wxChoice* m_keuze;
  wxStaticText* m_redenen;
  wxCheckBox* m_filter;
  wxTreeCtrl* m_boom;
  wxImageList* m_iconen;

  // open/dicht-stand van de vijf delen en open objecten
  bool m_open[5] = {false, true, false, true, true};
  std::vector<int> m_open_objecten;
  wxTreeItemId m_delen[5];
  wxTimer m_timer;
  int m_breedte = 0;
};
