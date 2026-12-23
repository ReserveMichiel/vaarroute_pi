// Vaarroute plugin: ligplekken onderweg van de LVBHB
// (Landelijke Vereniging tot Behoud van het Historisch Bedrijfsvaartuig).
// License: GPLv3+
//
// De lijst met alle ligplekken wordt hooguit 1x per week opgehaald (één
// opvraging). De details van een plek (toelating, havengeld, voorzieningen…)
// pas als de schipper de plek aanklikt, of langs een geplande route; met een
// pauze tussen de opvragingen. Alles wordt bewaard, zodat het aan boord
// zonder internet ook werkt.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include <wx/bitmap.h>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

struct Ligplek {
  long id = 0;
  wxString naam, beschrijving, plaats, vaarwater, bijgewerkt;
  int cat = 0;
  double lat = 0, lon = 0;
  int diepgang_cm = 0;  // 0 = onbekend
};

struct LigplekDetails {
  wxString bijgewerkt;  // 'bijgewerkt' van de plek toen de details werden opgehaald
  std::vector<std::pair<wxString, wxString>> kenmerken;  // naam, tekst
  std::vector<std::pair<wxString, wxString>> websites;   // omschrijving, adres
};

struct LvbhbCategorie {
  int id = 0;
  wxString naam, beschrijving, icoon;  // icoon: bestandsnaam
};

class Lvbhb : public wxEvtHandler {
public:
  explicit Lvbhb(const wxString& map);
  ~Lvbhb() override;

  /// Wat er al bewaard is inlezen.
  void Laad();
  /// De lijst ophalen als hij er niet is of ouder is dan een week (of 'nu').
  void Controleer(bool nu);
  void Stop();

  const std::vector<Ligplek>& Alle() const { return m_plekken; }
  const Ligplek* Plek(long id) const;
  const LvbhbCategorie* Categorie(int id) const;
  wxString CategorieNaam(int id) const;
  /// Icoon van de categorie op deze maat (beeldpunten), of een ongeldige bitmap.
  wxBitmap Icoon(int cat, int maat);
  /// Bewaarde details, of nullptr. 'actueel': ook bij de laatste versie van de plek.
  const LigplekDetails* Details(long id, bool* actueel = nullptr) const;
  /// Details (opnieuw) ophalen als dat nodig is; voorrang: de schipper wacht erop.
  void VraagDetails(long id, bool voorrang);
  bool DetailsBezig(long id) const;
  wxDateTime LijstDatum() const;

  bool OpKaart() const { return m_op_kaart; }
  void ZetOpKaart(bool aan);

  /// Lijst of details veranderd: opnieuw tekenen / venster bijwerken.
  std::function<void()> gewijzigd;
  /// Zolang dit true geeft (de vaarweggegevens worden opgehaald) wachten we.
  std::function<bool()> wacht;

  static const char* SITE;

private:
  struct Taak {
    enum Soort { CATEGORIEEN, LIJST, ICOON, KENMERKEN, WEBSITES } soort;
    wxString url, bestand;
    long id = 0;
  };
  void Voeg(const Taak& t, bool voorrang);
  void Volgende();
  void OnDownload(wxEvent& e);
  void Klaar(const Taak& t, bool gelukt);
  void LeesLijst();
  void LeesCategorieen();
  void LeesDetails();
  void BewaarDetails() const;
  wxString Pad(const wxString& naam) const;

  wxString m_map;
  std::vector<Ligplek> m_plekken;
  std::map<long, size_t> m_index;
  std::map<int, LvbhbCategorie> m_categorieen;
  std::map<long, LigplekDetails> m_details;
  std::map<long, LigplekDetails> m_half;  // kenmerken binnen, websites nog niet
  std::map<std::pair<int, int>, wxBitmap> m_iconen;
  std::deque<Taak> m_wachtrij;
  std::set<long> m_bezig;  // ids met details in de wachtrij
  bool m_downloadt = false;
  Taak m_huidig;
  long m_handle = 0;
  wxTimer m_pauze;
  bool m_op_kaart = true;
};
