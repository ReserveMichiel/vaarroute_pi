// Vaarroute plugin: opgeslagen reizen (van, naar, via; zonder periode).
// License: GPLv3+
#pragma once

#include <vector>

#include <wx/wx.h>

struct ReisPunt {
  bool gezet = false, gps = false;  // gps: 'mijn positie' op het moment van plannen
  double lat = 0, lon = 0;
  wxString naam;  // opgeslagen plek, of leeg
};

struct OpgeslagenReis {
  wxString naam;
  ReisPunt van, naar;
  std::vector<ReisPunt> via;
  wxArrayString via_vaarweg;
  wxArrayString route_vaarwegen;  // de gekozen route, om hem opnieuw te herkennen
};

class Reizen {
public:
  explicit Reizen(const wxString& bestand) : m_bestand(bestand) {}
  bool Laad();
  bool Bewaar() const;
  const std::vector<OpgeslagenReis>& Alle() const { return m_reizen; }
  /// Voegt toe, of vervangt een reis met dezelfde naam.
  void Zet(const OpgeslagenReis& r);
  void Verwijder(size_t i);
  void Hernoem(size_t i, const wxString& naam);

private:
  wxString m_bestand;
  std::vector<OpgeslagenReis> m_reizen;
};

/// Venster om opgeslagen reizen te hernoemen en te verwijderen.
void BeheerReizen(wxWindow* ouder, Reizen* reizen);
