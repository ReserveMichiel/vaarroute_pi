// Test: het paneel en de vensters van de plugin worden bij het uitschakelen
// meteen en zonder herteken-ronde weggehaald.
//
// Aanleiding: crash bij het vervangen van de plugin (23-12-2026, OpenCPN 5.14.2,
// OpenGL, Intel-driver): DeInit riep aui->Update() aan, dat het kaartvenster
// direct opnieuw liet tekenen terwijl Opties open stond.
#include <cstdio>

#include <wx/aui/aui.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/wx.h>

#include "afsluiten.h"
#include "ligplekvenster.h"
#include "lvbhb.h"

extern const wxEventType wxEVT_DOWNLOAD_EVENT;
const wxEventType wxEVT_DOWNLOAD_EVENT = wxNewEventType();

namespace {
int fouten = 0;
void Controleer(bool goed, const char* wat) {
  printf("%s %s\n", goed ? "goed " : "FOUT ", wat);
  if (!goed) fouten++;
}

/// Paneel dat bijhoudt of het echt is weggegooid.
class Paneel : public wxPanel {
public:
  Paneel(wxWindow* ouder, bool* weg) : wxPanel(ouder), m_weg(weg) {
    auto* k = new wxButton(this, wxID_ANY, "knop");
    // nog openstaand werk, zoals in het echte paneel
    k->CallAfter([] {});
    CallAfter([] {});
  }
  ~Paneel() override { *m_weg = true; }

private:
  bool* m_weg;
};

bool InUitstel(wxObject* o) { return wxPendingDelete.Member(o); }
}  // namespace

class App : public wxApp {
public:
  bool OnInit() override {
    auto* frame = new wxFrame(nullptr, wxID_ANY, "OpenCPN (test)", wxDefaultPosition, wxSize(900, 600));
    auto* kaart = new wxPanel(frame);
    // het 'kaartvenster': elke herindeling (aui->Update) geeft het een nieuwe maat
    int herindelingen = 0;
    kaart->Bind(wxEVT_SIZE, [&](wxSizeEvent& e) {
      herindelingen++;
      e.Skip();
    });
    wxAuiManager aui(frame);
    aui.AddPane(kaart, wxAuiPaneInfo().Name("kaart").CenterPane());
    bool weg = false;
    auto* paneel = new Paneel(frame, &weg);
    aui.AddPane(paneel, wxAuiPaneInfo().Name("VaarroutePaneel").Right().BestSize(380, 500));
    aui.Update();
    frame->Show();
    wxYield();
    herindelingen = 0;

    VerwijderPaneel(&aui, paneel);
    Controleer(herindelingen == 0, "geen herindeling (aui->Update) bij het weghalen van het paneel");
    Controleer(!aui.GetPane("VaarroutePaneel").IsOk(), "paneel is uit de AUI-indeling");
    Controleer(weg, "paneel is meteen weggegooid");
    Controleer(!InUitstel(paneel), "paneel staat niet op de lijst 'later weggooien'");

    // het venster van een LVBHB-ligplek
    wxString map = wxFileName::CreateTempFileName("lvbhb");
    wxRemoveFile(map);
    wxFileName::Mkdir(map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxFFile(map + "/ligplekken.json", "w")
        .Write(R"([{"id":1,"name":"Proefplek","categorie_id":1,"description":"<p>Test&nbsp;plek</p>","lat":51.5,"lng":5.1,"maximale_diepgang":90,"lastUpdate":"2026-01-01"}])");
    wxFFile(map + "/categorieen.json", "w").Write(R"([{"id":1,"name":"Wachtplek","icon_url":"x/nWacht50.png"}])");
    {
      Lvbhb lv(map);
      lv.Laad();
      Controleer(lv.Alle().size() == 1 && lv.Alle()[0].beschrijving == "Test plek",
                 "LVBHB-lijst gelezen, HTML eruit");
      size_t voor = wxTopLevelWindows.GetCount();
      LigplekVenster::Toon(frame, &lv, 1, 1.10, "ReserveV", nullptr, nullptr);
      Controleer(wxTopLevelWindows.GetCount() == voor + 1, "venster van de ligplek is open");
      wxWindow* v = wxTopLevelWindows.GetLast()->GetData();
      LigplekVenster::Sluit();
      Controleer(wxTopLevelWindows.GetCount() == voor, "venster van de ligplek meteen weg");
      Controleer(!InUitstel(v), "ligplekvenster staat niet op de lijst 'later weggooien'");
      lv.Stop();
    }
    wxFileName::Rmdir(map, wxPATH_RMDIR_RECURSIVE);

    aui.UnInit();
    frame->Destroy();
    printf(fouten ? "\n%d FOUT(EN)\n" : "\nalles goed\n", fouten);
    m_uit = fouten ? 1 : 0;
    CallAfter([this] { ExitMainLoop(); });
    return true;
  }
  int OnExit() override { return m_uit; }
  int OnRun() override {
    wxApp::OnRun();
    return m_uit;
  }

private:
  int m_uit = 0;
};

wxIMPLEMENT_APP(App);
