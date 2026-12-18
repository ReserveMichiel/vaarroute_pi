// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#pragma once

#include <set>
#include <vector>

#include <wx/wx.h>
#include <wx/imaglist.h>
#include <wx/treectrl.h>
#include <wx/datectrl.h>
#include <wx/dateevt.h>

#include "netwerk.h"

#include "reis.h"
#include "plekken.h"

class VaarroutePi;
class Legenda;

// kleuren van de bolletjes (lijst en kaart)
const wxColour KLEUR_ACTIE(226, 75, 74);     // actie nodig, blokkeert
const wxColour KLEUR_KRUIP(239, 159, 39);    // alleen op kruiphoogte
const wxColour KLEUR_WETEN(29, 158, 160);    // goed om te weten
const wxColour KLEUR_OBJECT(127, 119, 221);  // brug die open moet, sluis

/// Afstand in de eenheid die in OpenCPN is ingesteld, bijv. "12,3 km".
wxString Afstand(double km, int decimalen = 1);
/// Snelheid in de eenheid van OpenCPN, bijv. "11,1 km/u".
wxString Snelheid(double kn);
wxString SnelheidEenheid();

/// Het paneel bestaat uit drie lijsten onder elkaar:
///  - Gepasseerde objecten: een balk die meegroeit als hij open is;
///  - Actueel: een vast kader met de marifoonsector en de eerstvolgende
///    objecten, altijd zichtbaar en zo hoog als de inhoud;
///  - de rest van de route, die scrolt; met een legenda die ook filtert.
/// Open/dicht wordt bijgehouden via de klik-gebeurtenissen, zodat het bijwerken
/// van afstanden niets openklapt wat de gebruiker heeft dichtgeklapt.
class RoutePaneel : public wxPanel {
public:
  RoutePaneel(wxWindow* ouder, VaarroutePi* plugin);
  ~RoutePaneel() override;

  void ToonReis(const Reis* reis);
  /// Voor het afsluiten: alle gebeurtenissen loskoppelen en de lijsten leegmaken,
  /// zodat er tijdens het opruimen niets meer naar de plugin wordt doorgegeven.
  void Afsluiten();
  /// Nieuwe scheepspositie: km langs de route en snelheid (kn).
  void ZetPositie(double km, double sog_kn, bool op_route);

  int GekozenRoute() const { return m_route; }
  bool FilterAan() const { return m_filter->GetValue(); }
  /// Index van het eerstvolgende object (voor de kaart), of -1.
  int Eerstvolgend() const { return m_eerstvolgend; }
  double PositieKm() const { return m_km; }
  /// Selecteer een object in de lijst (na een klik op de kaart), zonder openklappen.
  void SelecteerObject(int index);
  /// Selecteer een marifoonsector in de lijst (na een klik op de kaart).
  void SelecteerSector(int index);
  int GekozenSector() const { return m_gekozen_sector; }
  /// Statusregel van de vaarweggegevens; bezig=true toont een lopende actie.
  void ZetGegevensStatus(const wxString& tekst, bool bezig);

  // plannen
  /// soort 0 = start, 1 = via, 2 = eind (rechts klikken op de kaart).
  void ZetPlanPunt(int soort, double lat, double lon);
  void ZetNetwerkStatus(const wxString& tekst);
  void ZetVaarwegnamen(const wxArrayString& namen);
  void ToonSchip();
  /// Punten van de planning, om op de kaart te tekenen: (soort, positie).
  std::vector<std::pair<int, LL>> PlanPunten() const;
  bool PlanblokOpen() const { return m_planblok && m_planblok->IsShown(); }

private:
  enum Soort { KOP_AFSTAND, KOP_EERST, KOP_GEPASSEERD, DETAIL, SECTOR_NU, SECTOR_STRAKS,
               SECTOR_LIJST, DEEL };

  wxTreeCtrl* MaakBoom(int id);
  void Bouw();
  void BouwLijst(const std::vector<int>& gep, const std::vector<int>& voor);
  void ScrollNaarActueel();
  void ControleerScroll();
  void ZetSectorRegel();
  void WerkAfstandenBij();
  void WerkRestBij();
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
  void VoegRegelsToe(wxTreeCtrl* boom, wxTreeItemId ouder, const wxString& tekst, int diepte,
                     const wxColour& kleur = wxNullColour);

  struct PlanPunt {
    bool gps = false, gezet = false, eigen = false;  // eigen: GPS-positie op moment van invullen
    LL p;
    wxString naam;  // opgeslagen plek
  };
  void BouwPlanblok(wxSizer* hoofd);
  void VulPlanblok();
  void OnPlan(wxCommandEvent&);
  wxString PuntTekst(const PlanPunt& p) const;
  wxString Vaartijd(double km, int bruggen, int sluizen) const;
  void OnRoute(wxCommandEvent&);
  void OnFilter(wxCommandEvent&);
  void OnLaad(wxCommandEvent&);
  void OnNaarRoute(wxCommandEvent&);
  void OnSelectie(wxTreeEvent&);
  void OnOpenDicht(wxTreeEvent&);
  void OnGrootte(wxSizeEvent&);
  void OnTimer(wxTimerEvent&);
  void KiesPlek(int soort);
  void WerkLegendaBij();
  /// 0 actie nodig, 1 kruiphoogte, 2 goed om te weten, 3 brug/sluis, -1 vrij
  static int Categorie(const Object& o);

  VaarroutePi* m_plugin;
  const Reis* m_reis = nullptr;
  int m_route = 0;
  double m_km = 0, m_sog = 0;
  bool m_op_route = false;
  int m_eerstvolgend = -1;
  wxLongLong m_laatst_bijgewerkt = 0;
  bool m_bezig = false;  // tijdens opbouwen geen open/dicht-gebeurtenissen verwerken
  bool m_dicht = false;  // afgesloten: niets meer doen

  wxStaticText* m_titel;
  wxStaticText* m_info;
  wxChoice* m_keuze;
  wxStaticText* m_redenen;
  wxCheckBox* m_filter;
  Legenda* m_legenda = nullptr;
  wxStaticText* m_sector_regel = nullptr;
  wxTreeItemId m_actueel_item, m_eerste_zichtbaar;
  wxLongLong m_zelf_gescrold = 0;
  int m_soort_filter = -1;  // legenda: alleen deze categorie tonen
  int m_gekozen_sector = -1;
  wxStaticText* m_actueel_kop;
  wxTreeCtrl* m_gep;
  wxTreeCtrl* m_act;
  wxTreeCtrl* m_boom;
  wxImageList* m_iconen;
  wxStaticText* m_gegevens_status;
  wxButton* m_bijwerken;

  // wat de gebruiker open heeft staan
  bool m_gep_open = false;
  bool m_deel_open[3] = {true, true, true};  // [0]: rest van de route
  std::set<int> m_open_objecten;              // per lijst apart bijgehouden
  std::set<int> m_open_act;
  std::set<int> m_open_sector;

  int m_gekozen = -1;
  // planning
  wxPanel* m_planblok = nullptr;
  wxButton* m_plan_knop = nullptr;
  wxStaticText *m_schip_label = nullptr, *m_van_label = nullptr, *m_naar_label = nullptr;
  wxStaticText *m_netwerk_status = nullptr, *m_plan_melding = nullptr, *m_rest = nullptr;
  wxListBox* m_via_lijst = nullptr;
  wxTextCtrl* m_vaarweg_invoer = nullptr;
  wxDatePickerCtrl *m_datum_van = nullptr, *m_datum_tot = nullptr;
  PlanPunt m_van, m_naar;
  std::vector<PlanPunt> m_via;
  wxArrayString m_via_vaarweg;  // object dat gemarkeerd is (klik in lijst of op kaart)
  wxTimer m_timer;
  int m_breedte = 0;
};
