// Vaarweggegevens voor België, Duitsland en Frankrijk (uit EuRIS), wekelijks
// omgezet door een GitHub-workflow (tools/euris_omzetten.py) en als één zip
// gepubliceerd. De plugin haalt die zip op en pakt hem uit in een eigen map,
// die het vaarwegnet naast de gegevens van Rijkswaterstaat inleest.
#pragma once

#include <wx/datetime.h>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>

/// Zip (in het geheugen) uitpakken in een map; alleen .json/.txt, geen mappen.
bool PakUit(const std::string& zip, const wxString& map, int* aantal, wxString* fout);

class EurisOphalen : public wxEvtHandler {
public:
  EurisOphalen(const wxString& map, const wxString& url);
  ~EurisOphalen() override;

  /// Zonder 'nu' overslaan als het minder dan 7 dagen geleden is.
  void Controleer(bool nu);
  void Stop();
  bool Bezig() const { return m_bezig; }
  wxString Map() const { return m_map; }
  bool Aanwezig() const;
  /// Wanneer EuRIS de gegevens leverde (uit bron.txt) en wanneer wij ze ophaalden.
  wxDateTime Bron() const;
  wxDateTime LaatsteControle() const;

  std::function<void(const wxString& tekst, bool klaar, bool vernieuwd)> melding;
  std::function<bool()> wacht;

private:
  void Werk();
  void Meld(const wxString& tekst, bool klaar, bool vernieuwd);

  wxString m_map, m_url;
  std::thread m_draad;
  std::atomic<bool> m_bezig{false}, m_stop{false};
  int m_pogingen = 0;
  bool m_nu = false;
  wxTimer m_timer;
};
