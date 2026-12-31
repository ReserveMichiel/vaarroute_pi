// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#include "routepaneel.h"

#include <algorithm>
#include <cmath>
#include <set>

#include <wx/fileconf.h>
#include <wx/filedlg.h>
#ifdef __WXMSW__
#include <wx/msw/wrapcctl.h>
#endif
#include <wx/wrapsizer.h>

#include "vaarroute_pi.h"

#define U(s) wxString::FromUTF8(s)

namespace {

enum {
  ID_PLANNEN = wxID_HIGHEST + 300, ID_PLEKKEN, ID_MEER, ID_SCHIP, ID_PLAN, ID_BEWAAR_REIS,
  ID_OPGESLAGEN, ID_SLUIT, ID_GPS, ID_VAN_KAART, ID_VAN_PLEK, ID_NAAR_KAART, ID_NAAR_PLEK,
  ID_NAAR_BEWAAR, ID_VIA_PLUS, ID_KIES_STOP, ID_WIS, ID_START,
  // menu's
  ID_M_FILTER, ID_M_LAAD, ID_M_GPX, ID_M_BIJWERKEN, ID_M_PLEKKEN, ID_M_REIZEN, ID_M_VIA_PLEK,
  ID_M_VIA_KAART, ID_M_VIA_VAARWEG, ID_M_REIS_BEHEER, ID_M_LVBHB, ID_M_LVBHB_BIJWERKEN, ID_M_BUITENLAND,
  ID_M_REIS0  // ID_M_REIS0 + i: reis i
};

const char* MAANDEN[12] = {"januari", "februari", "maart",     "april",   "mei",      "juni",
                           "juli",    "augustus", "september", "oktober", "november", "december"};

/// "3–10 april 2027" uit twee ISO-datums
wxString Periode(const wxString& a, const wxString& b) {
  wxDateTime da, db;
  if (!da.ParseISODate(a) || !db.ParseISODate(b)) return a + " t/m " + b;
  wxString eind = wxString::Format("%d %s %d", db.GetDay(), MAANDEN[db.GetMonth()], db.GetYear());
  if (da.GetYear() == db.GetYear() && da.GetMonth() == db.GetMonth())
    return wxString::Format("%d", da.GetDay()) + U("–") + eind;
  return wxString::Format("%d %s", da.GetDay(), MAANDEN[da.GetMonth()]) + U(" – ") + eind;
}

wxStaticText* Label(wxWindow* ouder, const wxString& t, bool grijs = true) {
  auto* l = new wxStaticText(ouder, wxID_ANY, t);
  if (grijs) l->SetForegroundColour(ui::GRIJS);
  return l;
}

/// Datum als "23 dec 2026": de maand afgekort, in de taal van Windows.
void MaandAfgekort(wxDatePickerCtrl* d) {
#ifdef __WXMSW__
  ::SendMessageW((HWND)d->GetHWND(), DTM_SETFORMATW, 0, (LPARAM)L"d MMM yyyy");
#else
  (void)d;
#endif
}

wxWindow* Streep(wxWindow* ouder) {
  auto* s = new wxPanel(ouder, wxID_ANY, wxDefaultPosition, wxSize(-1, 1));
  s->SetBackgroundColour(ui::LIJN);
  return s;
}

}  // namespace

// Eenheden zoals ingesteld in OpenCPN (Opties → Weergave → Eenheden).
wxString AfstandEenheid() {
  wxString u = getUsrDistanceUnit_Plugin(-1);
  return u.IsEmpty() || u == "NMi" ? wxString("NM") : u;
}
wxString Afstand(double km, int decimalen) {
  return Getal(toUsrDistance_Plugin(km / 1.852, -1), decimalen) + " " + AfstandEenheid();
}
wxString SnelheidEenheid() {
  wxString u = getUsrSpeedUnit_Plugin(-1);
  if (u.IsEmpty() || u == "kts") return "kn";
  if (u == "km/h") return "km/u";
  return u;
}
wxString Snelheid(double kn) {
  return Getal(toUsrSpeed_Plugin(kn, -1), 1) + " " + SnelheidEenheid();
}

// ---------------------------------------------------------------------------
// Opbouw

RoutePaneel::RoutePaneel(wxWindow* ouder, VaarroutePi* plugin)
    : wxPanel(ouder, wxID_ANY), m_plugin(plugin) {
  SetBackgroundColour(ui::ACHTERGROND);
  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  BouwKop(hoofd);
  m_kop_streep = Streep(this);
  hoofd->Add(m_kop_streep, 0, wxEXPAND);

  // de lijst
  m_lijstdeel = new wxPanel(this);
  m_lijstdeel->SetBackgroundColour(ui::ACHTERGROND);
  auto* ld = new wxBoxSizer(wxVERTICAL);
  m_sector = new ui::SectorBalk(m_lijstdeel);
  ld->Add(m_sector, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_sector->Hide();
  m_redenen = new wxStaticText(m_lijstdeel, wxID_ANY, "");
  m_redenen->SetForegroundColour(ui::ROOD_TEKST);
  ld->Add(m_redenen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_redenen->Hide();
  m_legenda = new ui::Legenda(m_lijstdeel, [this](int soort) {
    m_toon[soort] = !m_toon[soort];
    BewaarToon();
    Bouw();
    m_plugin->Herteken();
  });
  ld->Add(m_legenda, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  ld->AddSpacer(FromDIP(6));
  ld->Add(Streep(m_lijstdeel), 0, wxEXPAND);
  m_lijst = new ui::ObjectLijst(m_lijstdeel, [this](const ui::ObjectLijst::Rij& r) {
    if (!m_reis || m_route >= (int)m_reis->routes.size()) return;
    const Route& route = m_reis->routes[m_route];
    m_zelf_gescrold = wxGetLocalTimeMillis();
    if (r.sector) {
      m_gekozen_sector = r.index;
      auto ll = route.PuntOpKm(std::max(route.marifoon[r.index].van_km, m_km));
      m_plugin->SpringNaar(ll.first, ll.second, -1);
    } else {
      m_gekozen_sector = -1;
      const Object& o = route.objecten[r.index];
      m_plugin->SpringNaar(o.lat, o.lon, r.index);
    }
  });
  ld->Add(m_lijst, 1, wxEXPAND);
  m_lijstdeel->SetSizer(ld);
  hoofd->Add(m_lijstdeel, 1, wxEXPAND);

  BouwPlandeel(hoofd);
  hoofd->Add(Streep(this), 0, wxEXPAND);
  BouwVoet(hoofd);
  SetSizer(hoofd);
  LeesToon();
  WerkKaartVinkjesBij();

  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ToonPlannen(true); }, ID_PLANNEN);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_plugin->BeheerPlekken(); }, ID_PLEKKEN);
  Bind(wxEVT_BUTTON, &RoutePaneel::OnMeer, this, ID_MEER);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_plugin->BewerkSchip(); }, ID_SCHIP);
  ToonReis(nullptr);
}

RoutePaneel::~RoutePaneel() { Afsluiten(); }

void RoutePaneel::Afsluiten() {
  if (m_dicht) return;
  m_dicht = true;
  m_reis = nullptr;
  DeletePendingEvents();
  if (m_lijst) m_lijst->Zet(nullptr, {}, nullptr);
}

void RoutePaneel::BouwKop(wxSizer* hoofd) {
  auto* kop = new wxBoxSizer(wxHORIZONTAL);
  auto* teksten = new wxBoxSizer(wxVERTICAL);
  m_titel = new wxStaticText(this, wxID_ANY, "Vaarroute");
  wxFont f = m_titel->GetFont();
  f.SetPointSize(f.GetPointSize() + 2);
  f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
  m_titel->SetFont(f);
  m_titel->SetForegroundColour(ui::TEKST);
  teksten->Add(m_titel, 0, wxEXPAND);
  m_sub = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                           wxST_ELLIPSIZE_END);
  m_sub->SetForegroundColour(ui::GRIJS);
  teksten->Add(m_sub, 0, wxEXPAND | wxTOP, FromDIP(1));
  kop->Add(teksten, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
  kop->Add(new ui::Knop(this, ID_PLANNEN, "Routes", ui::Icoon::TERUG, 0,
                        U("Terug naar de routes en de planning")),
           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
  kop->Add(new ui::Knop(this, ID_PLEKKEN, "", ui::Icoon::BLADWIJZER, 0, U("Plaatsen")), 0,
           wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
  kop->Add(new ui::Knop(this, ID_MEER, "", ui::Icoon::MEER, 0, U("Meer")), 0,
           wxALIGN_CENTER_VERTICAL);
  m_kop = kop;
  hoofd->Add(kop, 0, wxEXPAND | wxALL, FromDIP(12));
}

void RoutePaneel::BouwVoet(wxSizer* hoofd) {
  auto* voet = new wxBoxSizer(wxVERTICAL);
  // kaartlagen aan en uit
  auto* lagen = new wxWrapSizer(wxHORIZONTAL);
  lagen->Add(Label(this, "Toon op kaart:"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
  m_toon_lvbhb = new wxCheckBox(this, wxID_ANY, U("LVBHB-plaatsen"));
  m_toon_plaatsen = new wxCheckBox(this, wxID_ANY, U("Mijn plaatsen"));
  lagen->Add(m_toon_lvbhb, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
  lagen->Add(m_toon_plaatsen, 0, wxALIGN_CENTER_VERTICAL);
  m_toon_lvbhb->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
    m_plugin->ZetLvbhbOpKaart(e.IsChecked());
  });
  m_toon_plaatsen->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
    m_plugin->ZetPlaatsenOpKaart(e.IsChecked());
  });
  voet->Add(lagen, 0, wxEXPAND | wxBOTTOM, FromDIP(6));
  auto* rij = new wxBoxSizer(wxHORIZONTAL);
  m_schip_label = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxST_ELLIPSIZE_END);
  m_schip_label->SetForegroundColour(wxColour(68, 68, 68));
  rij->Add(m_schip_label, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
  rij->Add(new ui::Knop(this, ID_SCHIP, "Wijzig", ui::Icoon::GEEN, 3, U("Scheepsgegevens")), 0,
           wxALIGN_CENTER_VERTICAL);
  voet->Add(rij, 0, wxEXPAND);
  m_gegevens_status = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                       wxST_ELLIPSIZE_END);
  m_gegevens_status->SetForegroundColour(ui::LICHTGRIJS);
  wxFont klein = m_gegevens_status->GetFont();
  klein.SetPointSize(std::max(7, klein.GetPointSize() - 1));
  m_gegevens_status->SetFont(klein);
  m_gegevens_status->SetLabel(U("Hulpmiddel, geen navigatiemiddel"));
  voet->Add(m_gegevens_status, 0, wxEXPAND | wxTOP, FromDIP(2));
  hoofd->Add(voet, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, FromDIP(10));
  ToonSchip();
}

bool RoutePaneel::Toont(const Object& o) const {
  int c = ui::Categorie(o);
  return m_toon[c < 0 ? 4 : c];
}

void RoutePaneel::WerkKaartVinkjesBij() {
  if (m_toon_lvbhb) m_toon_lvbhb->SetValue(m_plugin->LvbhbOpKaart());
  if (m_toon_plaatsen) m_toon_plaatsen->SetValue(m_plugin->PlaatsenOpKaart());
}

void RoutePaneel::LeesToon() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  c->SetPath("/PlugIns/Vaarroute");
  wxString t;
  if (c->Read("Toon", &t) && t.Length() == (size_t)ui::Legenda::N)
    for (int i = 0; i < ui::Legenda::N; i++) m_toon[i] = t[i] == '1';
}

void RoutePaneel::BewaarToon() const {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  wxString t;
  for (bool b : m_toon) t += b ? "1" : "0";
  c->SetPath("/PlugIns/Vaarroute");
  c->Write("Toon", t);
}

void RoutePaneel::BouwPlandeel(wxSizer* hoofd) {
  m_plandeel = new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                    wxVSCROLL);
  m_plandeel->SetBackgroundColour(ui::ACHTERGROND);
  m_plandeel->SetScrollRate(0, FromDIP(10));
  wxWindow* p = m_plandeel;
  auto* s = new wxBoxSizer(wxVERTICAL);

  // kop: icoon, titel, opgeslagen reizen, wissen
  auto* kop = new wxBoxSizer(wxHORIZONTAL);
  kop->Add(new ui::Knop(p, wxID_ANY, "", ui::Icoon::ROUTE, 3), 0, wxALIGN_CENTER_VERTICAL);
  auto* titel = new wxStaticText(p, wxID_ANY, "Reis plannen", wxDefaultPosition, wxDefaultSize,
                                 wxST_ELLIPSIZE_END);
  wxFont f = titel->GetFont();
  f.SetPointSize(f.GetPointSize() + 2);
  f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
  titel->SetFont(f);
  titel->SetForegroundColour(ui::TEKST);
  titel->SetMinSize(wxSize(FromDIP(40), -1));
  kop->Add(titel, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(6));
  m_reizen_knop = new ui::Knop(p, ID_OPGESLAGEN, U("Reizen ▾"), ui::Icoon::GEEN, 0,
                               U("Opgeslagen reizen"));
  kop->Add(m_reizen_knop, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
  kop->Add(new ui::Knop(p, ID_WIS, "Wis", ui::Icoon::WIS, 0, U("Alles wissen en opnieuw beginnen")),
           0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
  kop->Add(new ui::Knop(p, ID_MEER, "", ui::Icoon::MEER, 0, U("Meer")), 0, wxALIGN_CENTER_VERTICAL);
  s->Add(kop, 0, wxEXPAND | wxALL, FromDIP(12));

  auto* g = new wxFlexGridSizer(2, FromDIP(8), FromDIP(6));
  g->AddGrowableCol(1);
  auto rij = [&](const char* label, std::vector<wxWindow*> knoppen, ui::Knop* veld) {
    g->Add(Label(p, U(label)), 0, wxALIGN_CENTER_VERTICAL);
    auto* r = new wxBoxSizer(wxHORIZONTAL);
    veld->SetMinSize(wxSize(FromDIP(40), -1));
    r->Add(veld, 1, wxALIGN_CENTER_VERTICAL);
    for (auto* k : knoppen) r->Add(k, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(6));
    g->Add(r, 1, wxEXPAND);
  };
  // wanneer
  g->Add(Label(p, "Wanneer"), 0, wxALIGN_CENTER_VERTICAL);
  auto* per = new wxBoxSizer(wxHORIZONTAL);
  // met een kalendertje dat openklapt (op Windows is draaiknopjes de standaard)
  const long DATUMSTIJL = wxDP_DROPDOWN | wxDP_SHOWCENTURY;
  m_datum_van = new wxDatePickerCtrl(p, wxID_ANY, wxDefaultDateTime, wxDefaultPosition,
                                     wxDefaultSize, DATUMSTIJL);
  m_datum_tot = new wxDatePickerCtrl(p, wxID_ANY, wxDefaultDateTime, wxDefaultPosition,
                                     wxDefaultSize, DATUMSTIJL);
  for (auto* d : {m_datum_van, m_datum_tot}) {
    MaandAfgekort(d);
    d->SetMinSize(wxSize(FromDIP(60), -1));
  }
  m_datum_van->Bind(wxEVT_DATE_CHANGED, [this](wxDateEvent& e) {
    if (m_datum_tot->GetValue() < e.GetDate()) m_datum_tot->SetValue(e.GetDate());
  });
  per->Add(m_datum_van, 1, wxRIGHT, FromDIP(6));
  per->Add(Label(p, "t/m"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
  per->Add(m_datum_tot, 1);
  g->Add(per, 1, wxEXPAND);
  // van en naar
  m_van_veld = new ui::Knop(p, wxID_ANY, "", ui::Icoon::GEEN, 4);
  m_van_kaart = new ui::Knop(p, ID_VAN_KAART, "", ui::Icoon::SPELD, 0, U("Kies op de kaart"));
  rij("Van",
      {m_van_kaart, new ui::Knop(p, ID_GPS, "", ui::Icoon::RICHTKRUIS, 0, U("Mijn positie")),
       new ui::Knop(p, ID_VAN_PLEK, "", ui::Icoon::BLADWIJZER, 0, U("Kies een plaats"))},
      m_van_veld);
  m_naar_veld = new ui::Knop(p, wxID_ANY, "", ui::Icoon::GEEN, 4);
  m_naar_kaart = new ui::Knop(p, ID_NAAR_KAART, "", ui::Icoon::SPELD, 0, U("Kies op de kaart"));
  rij("Naar",
      {m_naar_kaart,
       new ui::Knop(p, ID_NAAR_PLEK, "", ui::Icoon::BLADWIJZER, 0, U("Kies een plaats")),
       new ui::Knop(p, ID_NAAR_BEWAAR, "", ui::Icoon::BEWAAR, 0, U("Bewaar als plaats"))},
      m_naar_veld);
  g->Add(Label(p, "Via"), 0, wxALIGN_TOP | wxTOP, FromDIP(4));
  m_via_paneel = new wxPanel(p);
  m_via_paneel->SetBackgroundColour(ui::ACHTERGROND);
  m_via_sizer = new wxWrapSizer(wxHORIZONTAL);
  m_via_paneel->SetSizer(m_via_sizer);
  m_via_paneel->SetMinSize(wxSize(FromDIP(40), -1));
  g->Add(m_via_paneel, 1, wxEXPAND);
  s->Add(g, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  auto* plan = new ui::Knop(p, ID_PLAN, "Plan route", ui::Icoon::GEEN, 1);
  plan->SetMinSize(wxSize(FromDIP(60), -1));
  knoppen->Add(plan, 1, wxRIGHT, FromDIP(8));
  knoppen->Add(new ui::Knop(p, ID_BEWAAR_REIS, "Bewaar reis", ui::Icoon::GEEN, 2), 0);
  s->Add(knoppen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));

  // hulpregel tijdens kiezen op de kaart
  m_kies_hint = new wxPanel(p);
  m_kies_hint->SetBackgroundColour(wxColour(255, 244, 214));
  auto* kh = new wxBoxSizer(wxHORIZONTAL);
  m_kies_tekst = new ui::Tekst(m_kies_hint, wxColour(90, 66, 0));
  kh->Add(m_kies_tekst, 1, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(8));
  kh->Add(new ui::Knop(m_kies_hint, ID_KIES_STOP, "Stop", ui::Icoon::GEEN, 3), 0,
          wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
  m_kies_hint->SetSizer(kh);
  s->Add(m_kies_hint, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_kies_hint->Hide();

  m_netwerk_status = new ui::Tekst(p, ui::GRIJS);
  s->Add(m_netwerk_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_plan_melding = new ui::Tekst(p, ui::ROOD_TEKST);
  s->Add(m_plan_melding, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(6));

  m_routes_kop = Label(p, "ROUTES");
  wxFont rk = m_routes_kop->GetFont();
  rk.SetWeight(wxFONTWEIGHT_SEMIBOLD);
  m_routes_kop->SetFont(rk);
  s->Add(m_routes_kop, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_routes_sizer = new wxBoxSizer(wxVERTICAL);
  s->Add(m_routes_sizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  m_afgevallen = new ui::Tekst(p, ui::ROOD_TEKST);  // een route valt af: opvallen
  s->Add(m_afgevallen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
  m_start = new ui::Knop(p, ID_START, "Start route A", ui::Icoon::GEEN, 1);
  m_start->SetMinSize(wxSize(FromDIP(60), FromDIP(40)));
  s->Add(m_start, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
  m_data_status = new ui::Tekst(p, ui::LICHTGRIJS);
  {
    wxFont f = m_data_status->GetFont();
    f.SetPointSize(std::max(7, f.GetPointSize() - 1));
    m_data_status->SetFont(f);
  }
  s->Add(m_data_status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
  s->AddSpacer(FromDIP(12));
  m_plandeel->SetSizer(s);
  hoofd->Add(m_plandeel, 1, wxEXPAND);
  m_plandeel->Hide();

  m_plandeel->Bind(wxEVT_BUTTON, &RoutePaneel::OnPlan, this, ID_PLAN);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { BewaarReis(); }, ID_BEWAAR_REIS);
  m_plandeel->Bind(wxEVT_BUTTON, &RoutePaneel::OnOpgeslagen, this, ID_OPGESLAGEN);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Wis(); }, ID_WIS);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { StartRoute(m_route); }, ID_START);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { StartKiezen(0); }, ID_VAN_KAART);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { StartKiezen(2); }, ID_NAAR_KAART);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KiesPlek(0); }, ID_VAN_PLEK);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KiesPlek(2); }, ID_NAAR_PLEK);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    m_plugin->StopKiezen();
    EindeKiezen();
  }, ID_KIES_STOP);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    PlanPunt pp;
    pp.gezet = pp.gps = true;
    double lat, lon;
    if (m_plugin->MijnPositie(&lat, &lon)) pp.p = LL{lon, lat};
    ZetPunt(0, pp);
    if (!m_plugin->MijnPositie(&lat, &lon))
      Melding(U("Positie nu onbekend: geen GPS-positie ontvangen. Bij het plannen wordt de "
                "positie van dat moment gebruikt."));
  }, ID_GPS);
  m_plandeel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    if (!m_naar.gezet) {
      Melding(U("Kies eerst een eindpunt om te bewaren."));
      return;
    }
    wxString naam;
    if (m_plugin->BewaarPlek(m_naar.p.lat, m_naar.p.lon, &naam)) {
      m_naar.naam = naam;
      VulPlandeel();
    }
  }, ID_NAAR_BEWAAR);
  m_van.gps = m_van.gezet = true;
  m_datum_van->SetValue(wxDateTime::Today());
  m_datum_tot->SetValue(wxDateTime::Today());
  VulPlandeel();
}

void RoutePaneel::Wis() {
  if (m_kiezen >= 0) {
    m_plugin->StopKiezen();
    EindeKiezen();
  }
  m_van = PlanPunt();
  m_van.gps = m_van.gezet = true;
  m_naar = PlanPunt();
  m_via.clear();
  m_via_vaarweg.Clear();
  m_gewenste_route.Clear();
  m_datum_van->SetValue(wxDateTime::Today());
  m_datum_tot->SetValue(wxDateTime::Today());
  Melding("");
  ZetNetwerkStatus("");
  m_plugin->WisReis();  // roept ToonReis(nullptr) aan
  VulPlandeel();
  m_plugin->Herteken();
}

void RoutePaneel::StartRoute(int i) {
  if (!m_reis || i < 0 || i >= (int)m_reis->routes.size()) return;
  if (i != m_route) KiesRoute(i);
  ToonPlannen(false);
  m_lijst->ScrollNaarActueel();
}

// ---------------------------------------------------------------------------
// De reis en de lijst

void RoutePaneel::LosVanReis() {
  m_reis = nullptr;
  if (m_lijst) m_lijst->Zet(nullptr, {}, nullptr);
}

void RoutePaneel::ToonReis(const Reis* reis) {
  LosVanReis();
  m_reis = reis;
  m_route = 0;
  m_gekozen_sector = -1;
  if (m_lijst) m_lijst->VergeetOpen();
  VulRoutekaarten();
  WerkKopBij();
  Bouw();
  if (!reis && !PlanblokOpen()) ToonPlannen(true);
}

wxString RoutePaneel::TijdTot(double km) const {
  double kn = m_sog > 0.5 ? m_sog : (m_reis ? m_reis->kruissnelheid : 6.0);
  int min = (int)std::lround(std::max(0.0, km) / (kn * 1.852) * 60);
  if (min < 60) return wxString::Format("%d min", min);
  return wxString::Format("%d u %02d", min / 60, min % 60);
}

wxString RoutePaneel::Vaartijd(double km, int bruggen, int sluizen, double extra_uur) const {
  double kn = m_reis ? m_reis->kruissnelheid : 6.0;
  if (kn <= 0) kn = 6.0;
  // kruissnelheid + 15 min per brug die open moet + 45 min per sluis
  // plus oponthoud volgens de scheepvaartberichten
  int min = (int)std::lround(km / (kn * 1.852) * 60 + 15 * bruggen + 45 * sluizen + 60 * extra_uur);
  return wxString::Format("ca. %d u %02d", min / 60, min % 60);
}

void RoutePaneel::WerkKopBij() {
  if (!m_reis || m_reis->routes.empty()) {
    m_titel->SetLabel(m_reis ? m_reis->naam : wxString("Geen reis"));
    m_sub->SetLabel("");
    Layout();
    m_redenen->Hide();
    return;
  }
  const Route& r = m_reis->routes[m_route];
  int open = 0, sluizen = 0;
  double extra = 0;
  for (const auto& o : r.objecten) {
    if (o.km < m_km) continue;
    if (o.status == "open") open++;
    if (o.soort == "sluis") sluizen++;
    extra += o.oponthoud_uur;
  }
  double rest = std::max(0.0, r.km - m_km);
  if (m_titel->GetLabel() != m_reis->naam) {
    m_titel->SetLabel(m_reis->naam);
    m_titel->Wrap(std::max(FromDIP(120), GetClientSize().GetWidth() - FromDIP(150)));
    Layout();
  }
  m_sub->SetLabel(wxString::Format("Route %c", char('A' + m_route)) + U(" · nog ") + Afstand(rest) +
                  U(" · ") + Vaartijd(rest, open, sluizen, extra));
  wxString tip = m_reis->schip + "\n" + Periode(m_reis->start, m_reis->eind) +
                 wxString::Format(U("\n%d bruggen open, %d sluizen"), open, sluizen);
  m_titel->SetToolTip(tip);
  m_sub->SetToolTip(tip);
  wxString red;
  for (const auto& x : r.redenen) red += U("✗ ") + x + "\n";
  if (!r.vrij_vanaf.IsEmpty()) red += U("→ weer mogelijk vanaf ") + r.vrij_vanaf;
  // stremmingen op de route (een deel van de reisperiode): bovenaan melden
  for (const auto& o : r.objecten) {
    if (o.km < m_km) continue;
    for (const auto& n : o.nts)
      if (n.stremming && n.ernst == 2) {
        red += (red.IsEmpty() || red.EndsWith("\n") ? "" : "\n") + (U("⚠ ") + o.naam + U(": ") + n.tekst) + "\n";
        break;
      }
  }
  red.Trim();
  if (red != m_redenen->GetLabel() || m_redenen->IsShown() == red.IsEmpty()) {
    m_redenen->SetLabel(red);
    m_redenen->Wrap(std::max(FromDIP(150), GetClientSize().GetWidth() - FromDIP(24)));
    m_redenen->Show(!red.IsEmpty());
    m_lijstdeel->Layout();
  }
}

void RoutePaneel::WerkSectorBij() {
  wxString naam, kanaal, rechts;
  if (m_reis && m_route < (int)m_reis->routes.size())
    for (const auto& sec : m_reis->routes[m_route].marifoon)
      if (m_km >= sec.van_km && m_km < sec.tot_km) {
        naam = sec.naam;
        kanaal = sec.kanaal;
        rechts = U("nog ") + Afstand(std::max(0.0, sec.tot_km - m_km));
        break;
      }
  bool tonen = !naam.IsEmpty();
  m_sector->Zet(naam, kanaal, rechts);
  if (m_sector->IsShown() != tonen) {
    m_sector->Show(tonen);
    m_lijstdeel->Layout();
  }
}

void RoutePaneel::WerkLegendaBij() {
  int aantal[ui::Legenda::N] = {0, 0, 0, 0, 0};
  if (m_reis && m_route < (int)m_reis->routes.size())
    for (const auto& o : m_reis->routes[m_route].objecten) {
      int c = ui::Categorie(o);
      if (o.km >= m_km) aantal[c < 0 ? 4 : c]++;
    }
  m_legenda->Zet(aantal, m_toon);
}

void RoutePaneel::Bouw() {
  if (m_dicht) return;
  m_eerstvolgend = -1;
  std::vector<ui::ObjectLijst::Rij> rijen;
  const Route* route = nullptr;
  if (m_reis && m_route < (int)m_reis->routes.size()) {
    route = &m_reis->routes[m_route];
    const Route& r = *route;
    size_t si = 0;
    bool actueel_gezet = false;
    auto sector = [&](size_t s) {
      ui::ObjectLijst::Rij x;
      x.sector = true;
      x.index = (int)s;
      rijen.push_back(x);
    };
    for (int i = 0; i < (int)r.objecten.size(); i++) {
      const Object& o = r.objecten[i];
      if (!Toont(o)) continue;
      bool gep = o.km < m_km;
      if (!gep && m_eerstvolgend < 0) m_eerstvolgend = i;  // voor de kaart
      if (!gep)
        for (; si < r.marifoon.size() && r.marifoon[si].van_km <= o.km; si++)
          if (r.marifoon[si].van_km > m_km) sector(si);
      ui::ObjectLijst::Rij x;
      x.index = i;
      x.gepasseerd = gep;
      if (!gep && !actueel_gezet) x.actueel = actueel_gezet = true;
      rijen.push_back(x);
    }
    for (; si < r.marifoon.size(); si++)
        if (r.marifoon[si].van_km > m_km) sector(si);
    if (!actueel_gezet && !rijen.empty()) {
      ui::ObjectLijst::Rij x;
      double rest = r.km - m_km;
      x.tekst = rest > 0.5 ? U("Geen objecten meer · nog ") + Afstand(rest) + U(" tot de bestemming")
                           : wxString("Aangekomen");
      x.actueel = true;
      rijen.push_back(x);
    }
  }
  m_lijst->Zet(route, std::move(rijen), [this](const ui::ObjectLijst::Rij& x) -> wxString {
    if (!m_reis) return "";
    const Route& r = m_reis->routes[m_route];
    if (x.sector) return Afstand(std::max(0.0, r.marifoon[x.index].van_km - m_km));
    double d = r.objecten[x.index].km - m_km;
    return x.actueel ? Afstand(std::max(0.0, d)) + U(" · ") + TijdTot(d) : Afstand(std::max(0.0, d));
  });
  WerkLegendaBij();
  WerkSectorBij();
  WerkKopBij();
  m_laatst_bijgewerkt = wxGetLocalTimeMillis();
  m_lijst->ScrollNaarActueel();
  m_eerste_zichtbaar = m_lijst->EersteZichtbaar();
  m_zelf_gescrold = 0;
}

void RoutePaneel::WerkAfstandenBij() {
  WerkKopBij();
  WerkSectorBij();
  m_lijst->WerkTekstenBij();
  ControleerScroll();
  m_laatst_bijgewerkt = wxGetLocalTimeMillis();
}

// Zelf gescrold of iets gekozen? Dan pas na een minuut terug naar het actuele object.
void RoutePaneel::ControleerScroll() {
  wxLongLong t = wxGetLocalTimeMillis();
  if (m_lijst->EersteZichtbaar() != m_eerste_zichtbaar && m_zelf_gescrold == 0)
    m_zelf_gescrold = t;
  if (m_zelf_gescrold != 0 && t - m_zelf_gescrold > 60000) {
    m_lijst->ScrollNaarActueel();
    m_eerste_zichtbaar = m_lijst->EersteZichtbaar();
    m_zelf_gescrold = 0;
  }
}

void RoutePaneel::ZetPositie(double km, double sog_kn, bool op_route) {
  m_sog = sog_kn;
  m_op_route = op_route;
  if (!op_route || !m_reis || m_route >= (int)m_reis->routes.size()) return;
  const Route& r = m_reis->routes[m_route];
  auto sectorstand = [&](double k) {
    int s = 0;
    for (size_t i = 0; i < r.marifoon.size(); i++)
      if (k >= r.marifoon[i].van_km && k < r.marifoon[i].tot_km) s = s * 31 + (int)i + 1;
    return s;
  };
  bool anders = sectorstand(km) != sectorstand(m_km);
  if (m_eerstvolgend >= 0 && r.objecten[m_eerstvolgend].km < km) anders = true;
  m_km = km;
  if (anders)
    Bouw();
  else if (wxGetLocalTimeMillis() - m_laatst_bijgewerkt > 10000)
    WerkAfstandenBij();
}

void RoutePaneel::SelecteerObject(int index) {
  m_gekozen_sector = -1;
  m_lijst->Selecteer(false, index);
  m_zelf_gescrold = wxGetLocalTimeMillis();
}

void RoutePaneel::SelecteerSector(int index) {
  m_gekozen_sector = index;
  m_lijst->Selecteer(true, index);
  m_zelf_gescrold = wxGetLocalTimeMillis();
}

void RoutePaneel::ZetGegevensStatus(const wxString& tekst, bool bezig) {
  m_gegevens_bezig = bezig;
  m_gegevens_tekst = tekst;
  ToonDataStatus();
}

void RoutePaneel::ZetBerichtenStatus(const wxString& tekst, bool bezig) {
  m_berichten_bezig = bezig;
  m_berichten_tekst = tekst;
  ToonDataStatus();
}

void RoutePaneel::ZetBuitenlandStatus(const wxString& tekst, bool) {
  m_buitenland_tekst = tekst;
  ToonDataStatus();
}

// Onder de routes: hoe actueel de gegevens zijn (en wat er bezig is).
void RoutePaneel::ToonDataStatus() {
  wxString t = m_gegevens_tekst;
  if (!m_berichten_tekst.IsEmpty()) t += (t.IsEmpty() ? "" : "\n") + m_berichten_tekst;
  if (!m_buitenland_tekst.IsEmpty()) t += (t.IsEmpty() ? "" : "\n") + m_buitenland_tekst;
  if (m_data_status) {
    m_data_status->Zet(t);
    m_data_status->SetToolTip(U("Bronnen: Rijkswaterstaat vaarweggegevens (CC0) en "
                                "scheepvaartberichten (vaarweginformatie.nl).\n"
                                "Buitenland: API/Service Fairways, RIS Index en Bridges incorporated "
                                "from EuRIS (eurisportal.eu).\n"
                                "Bijwerken via ⋯ › Gegevens bijwerken."));
    if (m_plandeel) {
      m_plandeel->Layout();
      m_plandeel->FitInside();
    }
  }
  if (m_gegevens_status) m_gegevens_status->SetToolTip(t);
}

void RoutePaneel::ToonSchip() {
  if (!m_schip_label) return;
  const Schip& s = m_plugin->HuidigSchip();
  const wxString maal = U(" × ");
  wxString h = Getal(s.hoogte, 2);
  if (s.KanStrijken()) h += "/" + Getal(s.Laagst(), 2);
  m_schip_label->SetLabel(s.naam + U(" · ") + Getal(s.lengte, 2) + maal + Getal(s.breedte, 2) +
                          maal + h + U(" m · ") + Snelheid(s.kruissnelheid));
  m_schip_label->SetToolTip(
      (s.KanStrijken() ? U("Lengte × breedte × hoogte/kruiphoogte")
                       : U("Lengte × breedte × hoogte")) +
      wxString::Format(U("\nVaartijd %02d:%02d–%02d:%02d"), s.vaar_van / 60, s.vaar_van % 60,
                       s.vaar_tot / 60, s.vaar_tot % 60));
}

// Menu achter de drie puntjes.
void RoutePaneel::OnMeer(wxCommandEvent& e) {
  wxMenu m;
  m.Append(ID_M_REIZEN, U("Opgeslagen reizen beheren…"));
  m.Append(ID_M_PLEKKEN, U("Plaatsen beheren…"));
  m.AppendCheckItem(ID_M_LVBHB, U("Toon LVBHB-plaatsen"))->Check(m_plugin->LvbhbOpKaart());
  m.AppendCheckItem(ID_M_BUITENLAND, U("Ook België, Duitsland en Frankrijk (EuRIS)"))
      ->Check(m_plugin->Buitenland());
  m.AppendSeparator();
  m.Append(ID_M_LAAD, U("Reis laden uit bestand…"));
  m.Append(ID_M_GPX, U("Route exporteren als GPX…"))->Enable(m_reis != nullptr);
  m.Append(ID_M_BIJWERKEN, U("Gegevens bijwerken (vaarwegen en berichten)"))
      ->Enable(!m_gegevens_bezig || !m_berichten_bezig);
  m.Append(ID_M_LVBHB_BIJWERKEN, U("LVBHB-ligplekken bijwerken"));
  wxWindow* knop = dynamic_cast<wxWindow*>(e.GetEventObject());
  int keuze = GetPopupMenuSelectionFromUser(
      m, knop ? ScreenToClient(knop->ClientToScreen(wxPoint(0, knop->GetSize().y)))
              : wxDefaultPosition);
  switch (keuze) {
    case ID_M_REIZEN: BeheerReizen(this, m_plugin->MijnReizen()); break;
    case ID_M_PLEKKEN:
      m_plugin->BeheerPlekken();
      WerkKaartVinkjesBij();
      break;
    case ID_M_LVBHB:
      m_plugin->ZetLvbhbOpKaart(!m_plugin->LvbhbOpKaart());
      WerkKaartVinkjesBij();
      break;
    case ID_M_LVBHB_BIJWERKEN: m_plugin->LvbhbBijwerken(); break;
    case ID_M_BUITENLAND: m_plugin->ZetBuitenland(!m_plugin->Buitenland()); break;
    case ID_M_LAAD: {
      wxFileDialog dlg(this, "Reis laden", "", "", "Reisbestanden (*.json)|*.json",
                       wxFD_OPEN | wxFD_FILE_MUST_EXIST);
      if (dlg.ShowModal() == wxID_OK) m_plugin->LaadReis(dlg.GetPath(), true);
      break;
    }
    case ID_M_GPX: m_plugin->ExporteerGPX(m_route); break;
    case ID_M_BIJWERKEN: m_plugin->GegevensBijwerken(); break;
    default: break;
  }
}

// ---------------------------------------------------------------------------
// Plannen

void RoutePaneel::ToonPlannen(bool tonen) {
  if (!tonen && m_kiezen >= 0) {
    m_plugin->StopKiezen();
    EindeKiezen();
  }
  m_plandeel->Show(tonen);
  m_lijstdeel->Show(!tonen);
  GetSizer()->Show(m_kop, !tonen, true);
  m_kop_streep->Show(!tonen);
  if (tonen) VulPlandeel();
  Layout();
  m_plandeel->FitInside();
  m_plugin->Herteken();
}

wxString RoutePaneel::PuntTekst(const PlanPunt& p) const {
  if (!p.gezet) return U("kies op de kaart of een plaats");
  if (!p.naam.IsEmpty()) return p.naam;
  if (p.gps) return U("Mijn positie (GPS)");
  return wxString::Format(U("%.4f° N  %.4f° O"), p.p.lat, p.p.lon);
}

void RoutePaneel::VulPlandeel() {
  m_van_veld->ZetTekst(PuntTekst(m_van));
  m_naar_veld->ZetTekst(PuntTekst(m_naar));
  m_van_veld->SetToolTip(PuntTekst(m_van));
  m_naar_veld->SetToolTip(PuntTekst(m_naar));
  // via: één chip per punt of vaarweg, klikken haalt hem weg
  m_via_sizer->Clear(true);
  int n = 0;
  auto chip = [&](const wxString& t, std::function<void()> weg) {
    auto* c = new ui::Knop(m_via_paneel, wxID_ANY, t, ui::Icoon::GEEN, 5, U("Klik om weg te halen"));
    c->Bind(wxEVT_BUTTON, [this, weg](wxCommandEvent&) {
      weg();
      CallAfter([this] {
        VulPlandeel();
        m_plugin->Herteken();
      });
    });
    m_via_sizer->Add(c, 0, wxRIGHT | wxBOTTOM, FromDIP(6));
    n++;
  };
  for (size_t i = 0; i < m_via.size(); i++)
    chip(m_via[i].naam.IsEmpty() ? wxString::Format("Punt %zu", i + 1) : m_via[i].naam,
         [this, i] {
           if (i < m_via.size()) m_via.erase(m_via.begin() + i);
         });
  for (size_t i = 0; i < m_via_vaarweg.size(); i++)
    chip(m_via_vaarweg[i], [this, i] {
      if (i < m_via_vaarweg.size()) m_via_vaarweg.RemoveAt(i);
    });
  m_via_plus = new ui::Knop(m_via_paneel, ID_VIA_PLUS, U("+ plaats, kaart of vaarweg"),
                            ui::Icoon::GEEN, 3);
  m_via_plus->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    wxMenu m;
    m.Append(ID_M_VIA_PLEK, U("Plaats…"));
    m.Append(ID_M_VIA_KAART, "Kies op de kaart");
    m.Append(ID_M_VIA_VAARWEG, U("Vaarweg…"));
    int k = m_via_plus->GetPopupMenuSelectionFromUser(m, wxPoint(0, m_via_plus->GetSize().y));
    // pas na deze klik: de knop zelf wordt bij het bijwerken opnieuw gemaakt
    CallAfter([this, k] {
      if (k == ID_M_VIA_PLEK) KiesPlek(1);
      if (k == ID_M_VIA_KAART) StartKiezen(1);
      if (k == ID_M_VIA_VAARWEG) VoegVaarwegToe();
    });
  });
  m_via_sizer->Add(m_via_plus, 0, wxBOTTOM, FromDIP(6));
  m_via_paneel->Layout();
  m_plandeel->Layout();
  m_plandeel->FitInside();
}

void RoutePaneel::ZetPunt(int soort, const PlanPunt& p) {
  if (soort == 0)
    m_van = p;
  else if (soort == 1)
    m_via.push_back(p);
  else
    m_naar = p;
  m_plan_melding->Zet("");
  VulPlandeel();
  m_plugin->Herteken();
}

void RoutePaneel::ZetPlanPunt(int soort, double lat, double lon, const wxString& naam) {
  PlanPunt p;
  p.gezet = true;
  p.p = LL{lon, lat};
  p.naam = naam;
  if (!PlanblokOpen()) ToonPlannen(true);
  ZetPunt(soort, p);
}

void RoutePaneel::KiesPlek(int soort) {
  static const char* T[3] = {"Van: kies een plaats", "Via: kies een plaats", "Naar: kies een plaats"};
  Plek pl;
  bool gekozen = m_plugin->KiesPlek(U(T[soort]), &pl);
  WerkKaartVinkjesBij();  // in het venster kan 'op de kaart tonen' veranderd zijn
  if (!gekozen) return;
  PlanPunt p;
  p.gezet = true;
  p.p = LL{pl.lon, pl.lat};
  p.naam = pl.naam;
  ZetPunt(soort, p);
}

void RoutePaneel::StartKiezen(int soort) {
  static const char* T[3] = {"Klik op de kaart voor het startpunt",
                             "Klik op de kaart voor een via-punt",
                             "Klik op de kaart voor het eindpunt"};
  m_kiezen = soort;
  m_kies_tekst->Zet(U(T[soort]) + U(" · Esc stopt"));
  m_kies_hint->Show();
  m_van_kaart->ZetActief(soort == 0);
  m_naar_kaart->ZetActief(soort == 2);
  m_plandeel->Layout();
  m_plandeel->FitInside();
  m_plugin->KiesOpKaart(soort);
}

void RoutePaneel::EindeKiezen() {
  m_kiezen = -1;
  m_kies_hint->Hide();
  m_van_kaart->ZetActief(false);
  m_naar_kaart->ZetActief(false);
  m_plandeel->Layout();
  m_plandeel->FitInside();
}

void RoutePaneel::VoegVaarwegToe() {
  wxDialog dlg(this, wxID_ANY, U("Via een vaarweg"));
  auto* s = new wxBoxSizer(wxVERTICAL);
  s->Add(new wxStaticText(&dlg, wxID_ANY, U("Naam van de vaarweg (bijv. Lek):")), 0, wxALL, 10);
  auto* t = new wxTextCtrl(&dlg, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(300), -1),
                           wxTE_PROCESS_ENTER);
  t->AutoComplete(m_vaarwegnamen);
  t->Bind(wxEVT_TEXT_ENTER, [&](wxCommandEvent&) { dlg.EndModal(wxID_OK); });
  s->Add(t, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);
  s->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 10);
  dlg.SetSizerAndFit(s);
  t->SetFocus();
  if (dlg.ShowModal() != wxID_OK) return;
  wxString n = t->GetValue().Strip(wxString::both);
  if (n.IsEmpty()) return;
  m_via_vaarweg.Add(n);
  VulPlandeel();
}

void RoutePaneel::Melding(const wxString& t) {
  m_plan_melding->Zet(t);
  m_plandeel->Layout();
  m_plandeel->FitInside();
}

void RoutePaneel::ZetNetwerkStatus(const wxString& tekst) {
  m_netwerk_status->Zet(tekst);
  m_plandeel->Layout();
  m_plandeel->FitInside();
}

std::vector<std::pair<int, LL>> RoutePaneel::PlanPunten() const {
  std::vector<std::pair<int, LL>> uit;
  if (m_van.gezet) uit.push_back({0, m_van.p});
  for (const auto& v : m_via) uit.push_back({1, v.p});
  if (m_naar.gezet) uit.push_back({2, m_naar.p});
  return uit;
}

void RoutePaneel::OnPlan(wxCommandEvent&) {
  Melding("");
  if (m_datum_van->GetValue().GetDateOnly() < wxDateTime::Today()) {
    Melding(U("Niet mogelijk: datum ligt in het verleden."));
    return;
  }
  LL van = m_van.p;
  if (m_van.gps) {  // 'mijn positie': de positie van nu
    double lat, lon;
    if (!m_plugin->MijnPositie(&lat, &lon)) {
      Melding(U("Geen GPS-positie: kies het vertrekpunt op de kaart of een plaats."));
      return;
    }
    van = LL{lon, lat};
  }
  if (!m_naar.gezet) {
    Melding(U("Kies eerst waarheen: op de kaart (speld) of een plaats."));
    return;
  }
  std::vector<LL> via;
  for (const auto& v : m_via) via.push_back(v.p);
  wxBusyCursor bezig;
  wxString fout = m_plugin->Plan(van, m_naar.p, via, m_via_vaarweg, m_datum_van->GetValue(),
                                 m_datum_tot->GetValue());
  if (!fout.IsEmpty()) Melding(fout);
}

// Na het plannen: een kaartje per route; een opgeslagen reis kiest weer 'zijn' route.
void RoutePaneel::VulRoutekaarten() {
  if (!m_routes_sizer) return;
  m_routes_sizer->Clear(true);
  m_kaarten.clear();
  bool er_zijn = m_reis && !m_reis->routes.empty();
  m_routes_kop->Show(er_zijn);
  if (er_zijn) {
    int keuze = 0;
    if (!m_gewenste_route.IsEmpty()) {
      std::set<wxString> wens(m_gewenste_route.begin(), m_gewenste_route.end());
      int beste = -1;
      for (size_t i = 0; i < m_reis->routes.size(); i++) {
        int n = 0;
        for (const auto& v : m_reis->routes[i].vaarwegen) n += (int)wens.count(v);
        if (n > beste) {
          beste = n;
          keuze = (int)i;
        }
      }
      m_gewenste_route.Clear();
    }
    for (size_t i = 0; i < m_reis->routes.size(); i++) {
      const Route& r = m_reis->routes[i];
      int actie = 0, kruip = 0, letop = 0, open = 0, sluizen = 0;
      double extra = 0;
      for (const auto& o : r.objecten) {
        int c = ui::Categorie(o);
        if (c == 0) actie++;
        if (c == 1) kruip++;
        if (c == 2) letop++;
        if (o.status == "open") open++;
        if (o.soort == "sluis") sluizen++;
        extra += o.oponthoud_uur;
      }
      std::vector<std::pair<wxColour, wxString>> pt;
      if (actie)
        pt.push_back({ui::ACTIE, r.stremmingen > 0
                                     ? wxString::Format(U("%d actie, waarvan %d stremming%s"), actie,
                                                        r.stremmingen, r.stremmingen > 1 ? "en" : "")
                                     : wxString::Format("%d actie", actie)});
      if (kruip) pt.push_back({ui::KRUIP, wxString::Format("%d kruiphoogte", kruip)});
      if (letop) pt.push_back({ui::LETOP, wxString::Format("%d let op", letop)});
      pt.push_back({ui::DOORVAART, wxString::Format("%d bruggen open", open)});
      pt.push_back({ui::DOORVAART, wxString::Format("%d sluizen", sluizen)});
      wxString rood;
      if (!r.Mogelijk()) {
        rood = r.status;
        for (const auto& x : r.redenen) rood += U(" · ") + x;
      }
      int ri = (int)i;
      auto* k = new ui::RouteKaart(m_plandeel, wxString::Format("Route %c", char('A' + i)),
                                   Afstand(r.km) + U(" · ") + Vaartijd(r.km, open, sluizen, extra), pt,
                                   rood, [this, ri] { KiesRoute(ri); },
                                   [this, ri] { StartRoute(ri); });
      m_kaarten.push_back(k);
      m_routes_sizer->Add(k, 0, wxEXPAND | wxBOTTOM, FromDIP(8));
    }
    m_route = keuze;
    for (size_t i = 0; i < m_kaarten.size(); i++) m_kaarten[i]->ZetGekozen((int)i == m_route);
  }
  m_start->ZetTekst(wxString::Format("Start route %c", char('A' + m_route)));
  m_start->Show(er_zijn);
  wxString af;
  if (m_reis)
    for (const auto& a : m_reis->afgevallen) af += (af.IsEmpty() ? "" : "\n") + a;
  if (m_afgevallen) m_afgevallen->Zet(af);
  m_plandeel->Layout();
  m_plandeel->FitInside();
}

void RoutePaneel::KiesRoute(int i) {
  if (!m_reis || i < 0 || i >= (int)m_reis->routes.size()) return;
  m_route = i;
  for (size_t k = 0; k < m_kaarten.size(); k++) m_kaarten[k]->ZetGekozen((int)k == i);
  m_start->ZetTekst(wxString::Format("Start route %c", char('A' + i)));
  m_gekozen_sector = -1;
  m_lijst->VergeetOpen();
  Bouw();
  m_plugin->Herteken();
}

// ---------------------------------------------------------------------------
// Opgeslagen reizen

void RoutePaneel::OnOpgeslagen(wxCommandEvent& e) {
  Reizen* rz = m_plugin->MijnReizen();
  if (!rz) return;
  wxMenu m;
  const auto& alle = rz->Alle();
  for (size_t i = 0; i < alle.size() && i < 40; i++) m.Append(ID_M_REIS0 + (int)i, alle[i].naam);
  if (alle.empty()) m.Append(wxID_ANY, "Nog geen opgeslagen reizen")->Enable(false);
  m.AppendSeparator();
  m.Append(ID_M_REIS_BEHEER, U("Beheren…"));
  wxWindow* knop = dynamic_cast<wxWindow*>(e.GetEventObject());
  int k = knop ? knop->GetPopupMenuSelectionFromUser(m, wxPoint(0, knop->GetSize().y))
               : GetPopupMenuSelectionFromUser(m);
  if (k == ID_M_REIS_BEHEER) {
    BeheerReizen(this, rz);
  } else if (k >= ID_M_REIS0 && k - ID_M_REIS0 < (int)alle.size()) {
    LaadOpgeslagen(alle[k - ID_M_REIS0]);
  }
}

void RoutePaneel::LaadOpgeslagen(const OpgeslagenReis& r) {
  auto punt = [](const ReisPunt& x) {
    PlanPunt p;
    p.gezet = x.gezet;
    p.gps = x.gps;
    p.p = LL{x.lon, x.lat};
    p.naam = x.naam;
    return p;
  };
  m_van = punt(r.van);
  m_naar = punt(r.naar);
  m_via.clear();
  for (const auto& v : r.via) m_via.push_back(punt(v));
  m_via_vaarweg = r.via_vaarweg;
  m_gewenste_route = r.route_vaarwegen;
  m_datum_van->SetValue(wxDateTime::Today());
  m_datum_tot->SetValue(wxDateTime::Today());
  VulPlandeel();
  Melding("");
  m_netwerk_status->Zet(U("‘") + r.naam + U("’ geladen. Kies wanneer en klik op Plan route."));
  m_plandeel->Layout();
  m_plugin->Herteken();
}

void RoutePaneel::BewaarReis() {
  Reizen* rz = m_plugin->MijnReizen();
  if (!rz) return;
  if (!m_naar.gezet) {
    Melding(U("Kies eerst een eindpunt; daarna kun je de reis bewaren."));
    return;
  }
  wxString voorstel = m_reis ? m_reis->naam : wxString();
  if (!m_van.naam.IsEmpty() && !m_naar.naam.IsEmpty())
    voorstel = m_van.naam + U(" → ") + m_naar.naam;
  wxString naam = wxGetTextFromUser(U("Naam van de reis"), U("Reis bewaren"), voorstel, this);
  naam = naam.Strip(wxString::both);
  if (naam.IsEmpty()) return;
  auto punt = [](const PlanPunt& p) {
    ReisPunt x;
    x.gezet = p.gezet;
    x.gps = p.gps;
    x.lat = p.p.lat;
    x.lon = p.p.lon;
    x.naam = p.naam;
    return x;
  };
  OpgeslagenReis r;
  r.naam = naam;
  r.van = punt(m_van);
  r.naar = punt(m_naar);
  for (const auto& v : m_via) r.via.push_back(punt(v));
  r.via_vaarweg = m_via_vaarweg;
  if (m_reis && m_route < (int)m_reis->routes.size())
    r.route_vaarwegen = m_reis->routes[m_route].vaarwegen;
  rz->Zet(r);
  if (rz->Bewaar())
    Melding("");
  else
    Melding("De reis kon niet worden bewaard.");
  m_netwerk_status->Zet(U("Reis ‘") + naam + U("’ bewaard."));
  m_plandeel->Layout();
}
