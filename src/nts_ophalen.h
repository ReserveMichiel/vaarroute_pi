// Scheepvaartberichten (NtS 4.0) ophalen bij vaarweginformatie.nl.
#pragma once

#include <wx/datetime.h>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

#include <atomic>
#include <functional>
#include <thread>

/// Eén POST-verzoek (blokkerend, voor een achtergronddraad). Windows: WinHTTP.
bool NtsPost(const wxString& url, const std::string& body, std::string* antwoord, wxString* fout);
/// Eén GET-verzoek (blokkerend; volgt doorverwijzingen, bijv. van GitHub).
bool HttpGet(const wxString& url, std::string* antwoord, wxString* fout);

/// Haalt de berichten voor vandaag-1 tot +120 dagen op, pagina voor pagina,
/// in een eigen draad, en bewaart ze als pagina.N.xml in de map.
class NtsOphalen : public wxEvtHandler {
public:
  explicit NtsOphalen(const wxString& map);
  ~NtsOphalen() override;

  /// Zonder 'nu' overslaan als het minder dan 24 uur geleden is.
  void Controleer(bool nu);
  void Stop();
  bool Bezig() const { return m_bezig; }
  wxString Map() const { return m_map; }
  /// Tijd van de laatste geslaagde ophaalbeurt (of ongeldig).
  wxDateTime LaatsteControle() const;
  /// Tot en met welke dag de berichten zijn opgevraagd.
  wxDateTime Tot() const;

  /// Statusmelding; klaar=true aan het eind (ook bij een fout).
  std::function<void(const wxString& tekst, bool klaar, bool vernieuwd)> melding;
  /// Mag er nu niet worden opgehaald (bijvoorbeeld omdat er al iets downloadt)?
  std::function<bool()> wacht;

private:
  void Werk(wxDateTime van, wxDateTime tot);
  void Meld(const wxString& tekst, bool klaar, bool vernieuwd);

  wxString m_map;
  std::thread m_draad;
  std::atomic<bool> m_bezig{false}, m_stop{false};
  int m_pogingen = 0;
  bool m_nu = false;
  wxTimer m_timer;
};
