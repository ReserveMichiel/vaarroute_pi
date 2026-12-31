#include "euris.h"

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/mstream.h>
#include <wx/textfile.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <memory>

#include "nts_ophalen.h"

#define U8(s) wxString::FromUTF8(s)

bool PakUit(const std::string& zip, const wxString& map, int* aantal, wxString* fout) {
  *aantal = 0;
  wxMemoryInputStream in(zip.data(), zip.size());
  wxZipInputStream z(in);
  if (!z.IsOk()) {
    *fout = "geen geldige zip";
    return false;
  }
  std::unique_ptr<wxZipEntry> e;
  while (e.reset(z.GetNextEntry()), e) {
    if (e->IsDir()) continue;
    // alleen de bestandsnaam (geen paden, geen '..'), en alleen onze soorten
    wxString naam = wxFileName(e->GetName(wxPATH_UNIX), wxPATH_UNIX).GetFullName();
    if (naam.IsEmpty() || naam.StartsWith(".")) continue;
    if (!naam.EndsWith(".json") && !naam.EndsWith(".txt")) continue;
    wxFFileOutputStream uit(wxFileName(map, naam).GetFullPath());
    if (!uit.IsOk()) {
      *fout = "kan niet schrijven: " + naam;
      return false;
    }
    z.Read(uit);
    if (z.GetLastError() != wxSTREAM_EOF && z.GetLastError() != wxSTREAM_NO_ERROR) {
      *fout = "zip beschadigd bij " + naam;
      return false;
    }
    (*aantal)++;
  }
  return *aantal > 0;
}

EurisOphalen::EurisOphalen(const wxString& map, const wxString& url) : m_map(map), m_url(url) {
  m_timer.SetOwner(this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Controleer(m_nu); }, m_timer.GetId());
}

EurisOphalen::~EurisOphalen() { Stop(); }

void EurisOphalen::Stop() {
  m_timer.Stop();
  m_stop = true;
  if (m_draad.joinable()) m_draad.join();
  m_bezig = false;
}

bool EurisOphalen::Aanwezig() const {
  return wxFileExists(wxFileName(m_map, "vaarwegvak.0.json").GetFullPath());
}

wxDateTime EurisOphalen::Bron() const {
  wxTextFile f(wxFileName(m_map, "bron.txt").GetFullPath());
  wxDateTime t;
  if (f.Exists() && f.Open() && f.GetLineCount() > 0) t.ParseISOCombined(f.GetLine(0).BeforeFirst('Z'));
  return t;
}

wxDateTime EurisOphalen::LaatsteControle() const {
  wxTextFile f(wxFileName(m_map, "datum.txt").GetFullPath());
  wxDateTime t;
  if (f.Exists() && f.Open() && f.GetLineCount() > 0) t.ParseISOCombined(f.GetLine(0));
  return t;
}

void EurisOphalen::Controleer(bool nu) {
  if (m_bezig) return;
  wxDateTime t = LaatsteControle();
  if (!nu && Aanwezig() && t.IsValid() && (wxDateTime::Now() - t).GetDays() < 7) return;
  if (wacht && wacht()) {  // er downloadt al iets: zo dadelijk nog eens
    if (++m_pogingen > 40) return;
    m_nu = m_nu || nu;
    m_timer.StartOnce(20000);
    return;
  }
  m_pogingen = 0;
  m_nu = false;
  if (m_draad.joinable()) m_draad.join();
  m_bezig = true;
  m_stop = false;
  Meld(U8("Buitenland (EuRIS) ophalen…"), false, false);
  m_draad = std::thread([this] { Werk(); });
}

void EurisOphalen::Meld(const wxString& tekst, bool klaar, bool vernieuwd) {
  if (klaar) m_bezig = false;
  CallAfter([this, tekst, klaar, vernieuwd] {
    if (melding) melding(tekst, klaar, vernieuwd);
  });
}

void EurisOphalen::Werk() {
  std::string zip;
  wxString fout;
  if (!HttpGet(m_url, &zip, &fout)) {
    Meld("Buitenland (EuRIS) niet opgehaald: " + fout, true, false);
    return;
  }
  if (m_stop) return;
  wxFileName::Mkdir(m_map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  wxString nieuw = wxFileName(m_map, "nieuw").GetFullPath();
  if (wxDirExists(nieuw)) wxFileName::Rmdir(nieuw, wxPATH_RMDIR_RECURSIVE);
  wxFileName::Mkdir(nieuw, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  int n = 0;
  if (!PakUit(zip, nieuw, &n, &fout) ||
      !wxFileExists(wxFileName(nieuw, "vaarwegvak.0.json").GetFullPath())) {
    wxFileName::Rmdir(nieuw, wxPATH_RMDIR_RECURSIVE);
    Meld("Buitenland (EuRIS): " + (fout.IsEmpty() ? wxString("onvolledig pakket") : fout), true, false);
    return;
  }
  // oude bestanden vervangen
  wxArrayString oud;
  wxDir::GetAllFiles(m_map, &oud, "*.json", wxDIR_FILES);
  for (const auto& p : oud) wxRemoveFile(p);
  wxArrayString nieuwe;
  wxDir::GetAllFiles(nieuw, &nieuwe, wxEmptyString, wxDIR_FILES);
  for (const auto& p : nieuwe)
    wxRenameFile(p, wxFileName(m_map, wxFileName(p).GetFullName()).GetFullPath(), true);
  wxFileName::Rmdir(nieuw, wxPATH_RMDIR_RECURSIVE);
  wxTextFile d(wxFileName(m_map, "datum.txt").GetFullPath());
  if (d.Exists()) d.Open(); else d.Create();
  d.Clear();
  d.AddLine(wxDateTime::Now().FormatISOCombined());
  d.Write();
  Meld(U8("Buitenland (EuRIS) bijgewerkt"), true, true);
}
