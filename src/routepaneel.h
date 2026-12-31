// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#pragma once

#include <vector>

#include <wx/datectrl.h>
#include <wx/dateevt.h>
#include <wx/wx.h>

#include "netwerk.h"
#include "plekken.h"
#include "reis.h"
#include "reizen.h"
#include "ui.h"

class VaarroutePi;

// kleuren van de bolletjes op de kaart (zelfde als in de lijst)
const wxColour KLEUR_ACTIE = ui::ACTIE;
const wxColour KLEUR_KRUIP = ui::KRUIP;
const wxColour KLEUR_WETEN = ui::LETOP;
const wxColour KLEUR_OBJECT = ui::DOORVAART;

/// Afstand in de eenheid die in OpenCPN is ingesteld, bijv. "12,3 km".
wxString Afstand(double km, int decimalen = 1);
/// Snelheid in de eenheid van OpenCPN, bijv. "11,1 km/u".
wxString Snelheid(double kn);
wxString SnelheidEenheid();

/// Het paneel: kop met reis en knoppen, de marifoonsector, de legenda en één
/// lijst in vaarvolgorde (gepasseerd grijs, het eerstvolgende object vet).
/// 'Reis plannen' vervangt de lijst door het planscherm met routekaartjes.
class RoutePaneel : public wxPanel {
public:
  RoutePaneel(wxWindow* ouder, VaarroutePi* plugin);
  ~RoutePaneel() override;

  void ToonReis(const Reis* reis);
  /// Vóór de reis in de plugin wordt vervangen: niets meer naar de oude routes laten wijzen.
  void LosVanReis();
  /// Voor het afsluiten: niets meer doorgeven aan de plugin.
  void Afsluiten();
  /// Nieuwe scheepspositie: km langs de route en snelheid (kn).
  void ZetPositie(double km, double sog_kn, bool op_route);

  int GekozenRoute() const { return m_route; }
  /// Wordt dit object getoond (in de lijst en op de kaart)? Volgt de legenda.
  bool Toont(const Object& o) const;
  /// Vinkjes 'Toon op kaart' bijwerken (na een wijziging elders).
  void WerkKaartVinkjesBij();
  /// Index van het eerstvolgende object (voor de kaart), of -1.
  int Eerstvolgend() const { return m_eerstvolgend; }
  double PositieKm() const { return m_km; }
  void SelecteerObject(int index);
  void SelecteerSector(int index);
  int GekozenSector() const { return m_gekozen_sector; }
  void ZetGegevensStatus(const wxString& tekst, bool bezig);
  void ZetBerichtenStatus(const wxString& tekst, bool bezig);
  void ZetBuitenlandStatus(const wxString& tekst, bool bezig);

  // plannen
  /// soort 0 = start, 1 = via, 2 = eind (rechts klikken of kiezen op de kaart).
  void ZetPlanPunt(int soort, double lat, double lon, const wxString& naam = wxString());
  /// Kiezen op de kaart is klaar of afgebroken.
  void EindeKiezen();
  void ZetNetwerkStatus(const wxString& tekst);
  void ZetVaarwegnamen(const wxArrayString& namen) { m_vaarwegnamen = namen; }
  void ToonSchip();
  std::vector<std::pair<int, LL>> PlanPunten() const;
  bool PlanblokOpen() const { return m_plandeel && m_plandeel->IsShown(); }
  /// Naam voor start en eind van een reis (plek, of leeg).
  wxString VanNaam() const { return m_van.naam; }
  wxString NaarNaam() const { return m_naar.naam; }

private:
  struct PlanPunt {
    bool gps = false, gezet = false;
    LL p;
    wxString naam;
  };

  void BouwKop(wxSizer* hoofd);
  void BouwPlandeel(wxSizer* hoofd);
  void BouwVoet(wxSizer* hoofd);
  void Bouw();
  void WerkKopBij();
  void WerkSectorBij();
  void WerkLegendaBij();
  void WerkAfstandenBij();
  void ControleerScroll();
  wxString TijdTot(double km) const;
  wxString Vaartijd(double km, int bruggen, int sluizen, double extra_uur = 0) const;

  void ToonPlannen(bool tonen);
  void VulPlandeel();
  void VulRoutekaarten();
  void KiesRoute(int i);
  wxString PuntTekst(const PlanPunt& p) const;
  void ZetPunt(int soort, const PlanPunt& p);
  void KiesPlek(int soort);
  void StartKiezen(int soort);
  void VoegVaarwegToe();
  void OnPlan(wxCommandEvent&);
  void OnMeer(wxCommandEvent&);
  void OnOpgeslagen(wxCommandEvent&);
  void BewaarReis();
  void LaadOpgeslagen(const OpgeslagenReis& r);
  void Melding(const wxString& t);
  void Wis();
  void LeesToon();
  void BewaarToon() const;
  void StartRoute(int i);

  VaarroutePi* m_plugin;
  const Reis* m_reis = nullptr;
  int m_route = 0;
  double m_km = 0, m_sog = 0;
  bool m_op_route = false;
  int m_eerstvolgend = -1;
  wxLongLong m_laatst_bijgewerkt = 0;
  bool m_dicht = false;
  bool m_toon[ui::Legenda::N] = {true, true, true, true, false};  // actie … vrij
  wxCheckBox *m_toon_lvbhb = nullptr, *m_toon_plaatsen = nullptr;
  int m_gekozen_sector = -1;
  size_t m_eerste_zichtbaar = 0;
  wxLongLong m_zelf_gescrold = 0;

  // kop en lijst
  wxStaticText *m_titel = nullptr, *m_sub = nullptr;
  wxSizer* m_kop = nullptr;
  wxWindow* m_kop_streep = nullptr;
  wxPanel* m_lijstdeel = nullptr;
  ui::SectorBalk* m_sector = nullptr;
  wxStaticText* m_redenen = nullptr;
  ui::Legenda* m_legenda = nullptr;
  ui::ObjectLijst* m_lijst = nullptr;
  // voet
  wxStaticText *m_schip_label = nullptr, *m_gegevens_status = nullptr;
  bool m_gegevens_bezig = false, m_berichten_bezig = false;
  wxString m_gegevens_tekst, m_berichten_tekst, m_buitenland_tekst;
  ui::Tekst* m_data_status = nullptr;
  ui::Tekst* m_afgevallen = nullptr;
  void ToonDataStatus();

  // planscherm
  wxScrolledWindow* m_plandeel = nullptr;
  ui::Knop *m_van_veld = nullptr, *m_naar_veld = nullptr;
  ui::Knop *m_van_kaart = nullptr, *m_naar_kaart = nullptr, *m_via_plus = nullptr;
  wxSizer* m_via_sizer = nullptr;
  wxPanel* m_via_paneel = nullptr;
  wxDatePickerCtrl *m_datum_van = nullptr, *m_datum_tot = nullptr;
  wxPanel* m_kies_hint = nullptr;
  ui::Tekst* m_kies_tekst = nullptr;
  ui::Tekst *m_netwerk_status = nullptr, *m_plan_melding = nullptr;
  ui::Knop *m_reizen_knop = nullptr, *m_start = nullptr;
  wxStaticText* m_routes_kop = nullptr;
  wxSizer* m_routes_sizer = nullptr;
  std::vector<ui::RouteKaart*> m_kaarten;
  int m_kiezen = -1;  // 0 van, 1 via, 2 naar: kiezen op de kaart loopt

  PlanPunt m_van, m_naar;
  std::vector<PlanPunt> m_via;
  wxArrayString m_via_vaarweg;
  wxArrayString m_gewenste_route;  // vaarwegen van een opgeslagen reis
  wxArrayString m_vaarwegnamen;
};
