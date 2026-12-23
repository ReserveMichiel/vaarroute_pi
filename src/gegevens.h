// Vaarroute plugin: vaarweggegevens van Rijkswaterstaat (FIS) aan boord.
// License: GPLv3+
//
// Bij het starten van OpenCPN (hooguit 1x per dag) wordt per laag het
// versienummer (geogeneration) opgevraagd; alleen gewijzigde lagen worden
// opnieuw opgehaald. Alles staat daarna lokaal, zodat plannen offline werkt.
#pragma once

#include <functional>
#include <map>
#include <vector>

#include <wx/event.h>
#include <wx/datetime.h>
#include <wx/string.h>

class wxJSONValue;

/// \uXXXX-codes in een JSON-bestand omzetten in gewone tekens (ter plekke).
bool SchoonJson(const wxString& pad);
/// JSON-bestand lezen; false bij een fout.
bool LeesJson(const wxString& pad, wxJSONValue* uit);
/// "23 dec 14:05"
wxString Datum(const wxDateTime& t);

struct Laag {
  const char* naam;
  int id;
  const char* velden;
  bool geometrie;
  double vereenvoudig;  // graden; 0 = niet
  bool dataservice = false;  // bedieningstijden: andere bron, mag ontbreken
};

/// De lagen die de plugin gebruikt (zie ook downloadplan.py).
extern const std::vector<Laag> LAGEN;

class Gegevens : public wxEvtHandler {
public:
  explicit Gegevens(const wxString& map);
  ~Gegevens() override;

  /// Start een controle. Zonder 'nu' wordt overgeslagen als de laatste
  /// controle minder dan 24 uur geleden was.
  void Controleer(bool nu);
  void Stop();
  bool Bezig() const { return m_stap != KLAAR; }

  wxString Map() const { return m_map; }
  /// Tijd van de laatste geslaagde controle, of ongeldig.
  wxDateTime LaatsteControle() const;
  /// Pad van de bestanden van een laag (één per pagina), in volgorde.
  wxArrayString Bestanden(const wxString& laag) const;
  /// Alle lagen die nodig zijn om te plannen zijn er.
  bool Compleet() const;
  /// Ook de aanvullende lagen (bedieningstijden) zijn er.
  bool AllesAanwezig() const;

  /// Wordt aangeroepen bij elke statuswijziging (tekst voor het paneel) en
  /// met klaar=true aan het eind (ook bij een fout).
  std::function<void(const wxString& tekst, bool klaar, bool vernieuwd)> melding;

private:
  enum Stap { KLAAR, VERSIES, LADEN };

  void VolgendeVersie();
  void VolgendePagina();
  void Download(const wxString& url, const wxString& bestand);
  void OnDownload(wxEvent& ev);
  void Afronden(bool gelukt, const wxString& fout);
  void LeesVersies();
  void BewaarVersies();
  wxString Tijdelijk() const;

  wxString m_map;
  Stap m_stap = KLAAR;
  long m_handle = 0;
  bool m_downloadt = false;

  std::map<wxString, long> m_versies;  // opgeslagen per laag
  std::map<wxString, long> m_nieuw;    // net opgevraagd
  size_t m_index = 0;                  // laag in LAGEN
  std::vector<size_t> m_teladen;       // lagen die opnieuw moeten
  size_t m_teladen_i = 0;
  int m_pagina = 0;
  wxString m_huidig_bestand;
  bool m_vernieuwd = false;
  bool m_geforceerd = false;
};
