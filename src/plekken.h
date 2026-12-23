// Vaarroute plugin: eigen plekken (ligplaatsen, droogvalplekken, ...).
// License: GPLv3+
#pragma once

#include <functional>
#include <vector>

#include <wx/wx.h>

/// Een opgeslagen plek, bijv. "Leiden (historische haven)".
struct Plek {
  wxString naam;
  wxString soort = "ligplaats";  // zie Plekken::Soorten()
  wxString notitie, telefoon;
  double lat = 0, lon = 0;
  wxString gebruikt;  // ISO-tijd van laatste gebruik in een planning; leeg = nooit

  /// Deel vóór de haakjes: "Leiden" bij "Leiden (Vliet graswal)".
  wxString Groep() const;
};

/// Alle plekken, bewaard als JSON-bestand in de map van de plugin.
class Plekken {
public:
  explicit Plekken(const wxString& bestand) : m_bestand(bestand) {}
  bool Laad();
  bool Bewaar() const;

  const std::vector<Plek>& Alle() const { return m_plekken; }
  Plek& operator[](size_t i) { return m_plekken[i]; }
  size_t size() const { return m_plekken.size(); }
  int Voeg(const Plek& p);
  void Verwijder(size_t i);
  void Gebruikt(size_t i);

  /// Indexen van plekken die bij de zoektekst passen (naam, soort, notitie);
  /// zonder zoektekst: laatst gebruikt eerst, dan op naam.
  std::vector<int> Zoek(const wxString& tekst) const;

  bool OpKaart() const { return m_op_kaart; }
  void ZetOpKaart(bool aan) { m_op_kaart = aan; }

  static const wxArrayString& Soorten();
  static wxColour Kleur(const wxString& soort);
  static wxString Letter(const wxString& soort);

private:
  wxString m_bestand;
  std::vector<Plek> m_plekken;
  bool m_op_kaart = true;
};

/// Venster om één plek te maken of te wijzigen. Geeft true bij OK.
bool BewerkPlek(wxWindow* ouder, Plek* p, bool nieuw);

/// Venster met alle plekken: zoeken, kiezen, wijzigen, verwijderen.
/// kiezen=true: met knop "Kies"; geeft de gekozen index terug (of -1).
/// Na wijzigingen wordt het bestand bewaard en 'gewijzigd' aangeroepen.
/// Met lvbhb: ook de LVBHB-ligplekken (alleen tonen en kiezen); een gekozen
/// ligplek komt in lvbhb_keuze en de functie geeft dan -2. diepgang: van het
/// eigen schip (m), om te laten zien of een ligplek diep genoeg is.
class Lvbhb;
int PlekkenVenster(wxWindow* ouder, Plekken* plekken, bool kiezen, const wxString& titel,
                   std::function<void()> gewijzigd, std::function<void(const Plek&)> toon,
                   Lvbhb* lvbhb = nullptr, double diepgang = 0, Plek* lvbhb_keuze = nullptr);
