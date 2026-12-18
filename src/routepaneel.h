// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#pragma once

#include <set>
#include <vector>

#include <wx/wx.h>
#include <wx/imaglist.h>
#include <wx/treectrl.h>

#include "reis.h"

class VaarroutePi;

/// Het paneel bestaat uit drie lijsten onder elkaar:
///  - Gepasseerde objecten: een balk die meegroeit als hij open is;
///  - Actueel: een vast kader met de marifoonsector en de eerstvolgende
///    objecten, altijd zichtbaar en zo hoog als de inhoud;
///  - de rest (Rest van de route, Actie nodig, Goed om te weten), die scrolt.
/// Open/dicht wordt bijgehouden via de klik-gebeurtenissen, zodat het bijwerken
/// van afstanden niets openklapt wat de gebruiker heeft dichtgeklapt.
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
  /// Selecteer een object in de lijst (na een klik op de kaart), zonder openklappen.
  void SelecteerObject(int index);
  /// Statusregel van de vaarweggegevens; bezig=true toont een lopende actie.
  void ZetGegevensStatus(const wxString& tekst, bool bezig);

private:
  enum Soort { KOP_AFSTAND, KOP_EERST, KOP_GEPASSEERD, DETAIL, SECTOR_NU, SECTOR_STRAKS,
               SECTOR_LIJST, DEEL };

  wxTreeCtrl* MaakBoom(int id);
  void Bouw();
  void BouwGepasseerd(const std::vector<int>& gep);
  void BouwActueel(const std::vector<int>& voor);
  void BouwRest(const std::vector<int>& voor);
  void WerkAfstandenBij();
  void WerkBoomBij(wxTreeCtrl* boom, wxTreeItemId item);
  void PasHoogtesAan();
  int ZichtbareRegels(wxTreeCtrl* boom, wxTreeItemId item) const;

  void VulKop();
  wxTreeItemId VoegObjectToe(wxTreeCtrl* boom, wxTreeItemId ouder, int index, Soort soort,
                             int diepte);
  wxString KopTekst(int index, Soort soort) const;
  wxString SectorTekst(int sector, Soort soort) const;
  wxString TijdTot(double km) const;
  void ZetOpen(wxTreeCtrl* boom, wxTreeItemId item, bool open);
  void Markeer(wxTreeCtrl* boom, wxTreeItemId item);

  wxArrayString Afbreken(const wxString& tekst, int diepte, bool vet = false) const;
  wxString Inkorten(const wxString& tekst, int diepte, bool vet = false) const;
  int Beschikbaar(int diepte) const;
  void VoegRegelsToe(wxTreeCtrl* boom, wxTreeItemId ouder, const wxString& tekst, int diepte);

  void OnRoute(wxCommandEvent&);
  void OnFilter(wxCommandEvent&);
  void OnLaad(wxCommandEvent&);
  void OnNaarRoute(wxCommandEvent&);
  void OnSelectie(wxTreeEvent&);
  void OnOpenDicht(wxTreeEvent&);
  void OnGrootte(wxSizeEvent&);
  void OnTimer(wxTimerEvent&);

  VaarroutePi* m_plugin;
  const Reis* m_reis = nullptr;
  int m_route = 0;
  double m_km = 0, m_sog = 0;
  bool m_op_route = false;
  int m_eerstvolgend = -1;
  wxLongLong m_laatst_bijgewerkt = 0;
  bool m_bezig = false;  // tijdens opbouwen geen open/dicht-gebeurtenissen verwerken

  wxStaticText* m_titel;
  wxStaticText* m_info;
  wxChoice* m_keuze;
  wxStaticText* m_redenen;
  wxCheckBox* m_filter;
  wxStaticText* m_actueel_kop;
  wxTreeCtrl* m_gep;
  wxTreeCtrl* m_act;
  wxTreeCtrl* m_boom;
  wxImageList* m_iconen;
  wxStaticText* m_gegevens_status;
  wxButton* m_bijwerken;

  // wat de gebruiker open heeft staan
  bool m_gep_open = false;
  bool m_deel_open[3] = {false, true, true};  // rest, actie nodig, goed om te weten
  std::set<int> m_open_objecten;              // per lijst apart bijgehouden
  std::set<int> m_open_act;
  std::set<int> m_open_sector;

  int m_gekozen = -1;  // object dat gemarkeerd is (klik in lijst of op kaart)
  wxTimer m_timer;
  int m_breedte = 0;
};
