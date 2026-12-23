// Vaarroute plugin: zelf getekende onderdelen van het paneel.
// License: GPLv3+
#pragma once

#include <functional>
#include <set>
#include <vector>

#include <wx/vscroll.h>
#include <wx/wx.h>

#include "reis.h"

namespace ui {

// kleuren (lijst, legenda en kaart)
const wxColour ACHTERGROND(250, 250, 250);
const wxColour TEKST(27, 27, 27);
const wxColour GRIJS(92, 92, 92);
const wxColour LICHTGRIJS(140, 140, 140);
const wxColour LIJN(228, 228, 228);
const wxColour BLAUW(31, 95, 163);
const wxColour ACTUEEL(227, 238, 250);
const wxColour GEKOZEN(207, 224, 245);
const wxColour ROOD_TEKST(179, 38, 30);
const wxColour ACTIE(217, 83, 79);
const wxColour KRUIP(227, 163, 58);
const wxColour LETOP(31, 143, 138);
const wxColour DOORVAART(124, 198, 141);
const wxColour GEPASSEERD(200, 200, 200);

/// 0 actie nodig, 1 kruiphoogte, 2 let op, 3 doorvaart (brug die open moet, sluis), -1 vrij
int Categorie(const Object& o);
wxColour KleurVan(int categorie);

enum class Icoon { GEEN, SPELD, BLADWIJZER, MEER, RICHTKRUIS, GPS, SLUIT, BEWAAR, PLUS, ROUTE, WIS, TERUG };

/// Platte knop: tekst en/of icoon, met afgeronde hoeken.
/// stijl: 0 grijs, 1 blauw (hoofdknop), 2 omlijnd blauw, 3 tekstlink, 4 veld (niet klikbaar),
/// 5 chip (lichtblauw, met kruisje).
class Knop : public wxWindow {
public:
  Knop(wxWindow* ouder, int id, const wxString& tekst, Icoon icoon = Icoon::GEEN, int stijl = 0,
       const wxString& tip = "");
  void ZetTekst(const wxString& t);
  void ZetActief(bool aan);  // bijv. kiezen-op-kaart loopt
  wxString Tekst() const { return m_tekst; }

private:
  wxSize DoGetBestSize() const override;
  void OnPaint(wxPaintEvent&);
  wxString m_tekst;
  Icoon m_icoon;
  int m_stijl;
  bool m_over = false, m_actief = false;
};

void TekenIcoon(wxGraphicsContext* gc, Icoon icoon, double x, double y, double maat,
                const wxColour& kleur);
/// "VHF 4"-label; omgekeerd = wit op blauw. Geeft de breedte terug.
int TekenVhf(wxDC& dc, const wxString& kanaal, int x, int y_midden, bool omgekeerd);
int VhfBreedte(wxDC& dc, const wxString& kanaal);

/// Blauwe balk: de marifoonsector waarin je nu vaart.
class SectorBalk : public wxWindow {
public:
  explicit SectorBalk(wxWindow* ouder);
  void Zet(const wxString& naam, const wxString& kanaal, const wxString& rechts);

private:
  wxSize DoGetBestSize() const override;
  void OnPaint(wxPaintEvent&);
  wxString m_naam, m_kanaal, m_rechts;
};

/// Legenda met aantallen per soort (actie, kruiphoogte, let op, doorvaart, vrij).
/// Klikken zet die ene soort uit of weer aan; de andere blijven zoals ze zijn.
class Legenda : public wxWindow {
public:
  static const int N = 5;
  Legenda(wxWindow* ouder, std::function<void(int)> klik);
  void Zet(const int aantal[N], const bool aan[N]);

private:
  wxString Tekst(int i) const;
  void Herschik();
  void OnPaint(wxPaintEvent&);
  void OnKlik(wxMouseEvent& e);
  std::function<void(int)> m_klik;
  int m_aantal[N] = {0, 0, 0, 0, 0};
  bool m_aan[N] = {true, true, true, true, false};
  wxRect m_vak[N];
};

/// Kaartje met een samenvatting van één route (in het planscherm).
class RouteKaart : public wxWindow {
public:
  RouteKaart(wxWindow* ouder, const wxString& titel, const wxString& maten,
             const std::vector<std::pair<wxColour, wxString>>& punten, const wxString& rood,
             std::function<void()> klik, std::function<void()> dubbel = nullptr);
  void ZetGekozen(bool g);

private:
  wxSize DoGetBestSize() const override;
  int Hoogte(int breedte) const;
  void OnPaint(wxPaintEvent&);
  wxString m_titel, m_maten, m_rood;
  std::vector<std::pair<wxColour, wxString>> m_punten;
  std::function<void()> m_klik, m_dubbel;
  bool m_gekozen = false, m_over = false;
};

/// Tekst die zich naar de beschikbare breedte afbreekt (in plaats van het
/// venster breder te maken dan het paneel).
class Tekst : public wxStaticText {
public:
  Tekst(wxWindow* ouder, const wxColour& kleur);
  void Zet(const wxString& t);
  wxString Volledig() const { return m_tekst; }

private:
  void Breek();
  wxString m_tekst;
  int m_breedte = -1;
};

/// De lijst met objecten en sectoren in vaarvolgorde, zelf getekend.
class ObjectLijst : public wxVScrolledWindow {
public:
  struct Rij {
    bool sector = false;
    int index = -1;  // object- of sectorindex in de route; -1: tekstregel
    bool gepasseerd = false, actueel = false;
    wxString tekst;  // alleen voor tekstregels
  };
  /// Tekst voor rechts op de eerste regel (afstand, tijd); gezet door het paneel.
  using RechtsFn = std::function<wxString(const Rij&)>;

  ObjectLijst(wxWindow* ouder, std::function<void(const Rij&)> gekozen);
  void Zet(const Route* route, std::vector<Rij> rijen, RechtsFn rechts);
  void WerkTekstenBij();  // afstanden opnieuw, zonder iets open of dicht te doen
  /// Markeer (en toon) een object of sector; geen openklappen.
  void Selecteer(bool sector, int index);
  void ScrollNaarActueel();
  /// Eerste zichtbare rij; om te zien of de gebruiker zelf gescrold heeft.
  size_t EersteZichtbaar() const { return GetVisibleRowsBegin(); }
  void VergeetOpen() { m_open.clear(); }

private:
  wxCoord OnGetRowHeight(size_t rij) const override;
  void OnPaint(wxPaintEvent&);
  void OnKlik(wxMouseEvent& e);
  void OnGrootte(wxSizeEvent& e);
  void TekenRij(wxDC& dc, size_t rij, const wxRect& r) const;
  // de regels onder de kop van een object, afgebroken op de breedte
  struct Regel {
    wxString links, rechts;  // rechts: uitgelijnde kolom (tijden)
    int inspring = 0;
    bool vet = false;
    wxColour kleur;
  };
  std::vector<Regel> Regels(const Rij& r, int breedte, wxDC& dc) const;
  bool IsOpen(const Rij& r) const;
  /// Verwijst de rij naar een object of sector dat in de route bestaat?
  bool Geldig(const Rij& r) const;

  const Route* m_route = nullptr;
  std::vector<Rij> m_rijen;
  RechtsFn m_rechts;
  std::function<void(const Rij&)> m_gekozen_fn;
  std::set<std::pair<bool, int>> m_open;
  std::pair<bool, int> m_gekozen{false, -1};
  mutable std::vector<int> m_hoogte;  // cache; -1 = opnieuw meten
};

}  // namespace ui
