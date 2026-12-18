// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#include "routepaneel.h"

#include <algorithm>
#include <cmath>

#include <wx/filedlg.h>

#include "vaarroute_pi.h"

#define U(s) wxString::FromUTF8(s)

namespace {

enum Icoon { IC_ROOD, IC_ORANJE, IC_PAARS, IC_GRIJS, IC_BLAUW, IC_LEEG };

wxBitmap Bolletje(const wxColour& kleur, int maat) {
  wxBitmap bmp(maat, maat, 32);
#if defined(__WXMSW__) || defined(__WXOSX__)
  bmp.UseAlpha();
#endif
  wxMemoryDC dc(bmp);
  dc.SetBackground(*wxWHITE_BRUSH);
  dc.Clear();
  if (kleur.IsOk()) {
    dc.SetPen(wxPen(kleur));
    dc.SetBrush(wxBrush(kleur));
    dc.DrawCircle(maat / 2, maat / 2, maat / 2 - 3);
  }
  dc.SelectObject(wxNullBitmap);
  wxImage img = bmp.ConvertToImage();
  img.SetMaskColour(255, 255, 255);
  return wxBitmap(img);
}

class ItemData : public wxTreeItemData {
public:
  explicit ItemData(int i) : index(i) {}
  int index;  // objectindex, of -1
};

enum { ID_ROUTE = wxID_HIGHEST + 300, ID_FILTER, ID_LAAD, ID_NAAR_ROUTE, ID_BOOM };

const char* DEELNAMEN[5] = {"Gepasseerde objecten", "Actueel", "Rest van de route",
                            "Actie nodig", "Goed om te weten"};

const char* MAANDEN[12] = {"januari", "februari", "maart",     "april",   "mei",      "juni",
                           "juli",    "augustus", "september", "oktober", "november", "december"};

/// "3–10 april 2027" uit twee ISO-datums
wxString Periode(const wxString& a, const wxString& b) {
  wxDateTime da, db;
  if (!da.ParseISODate(a) || !db.ParseISODate(b)) return a + " t/m " + b;
  wxString eind = wxString::Format("%d %s %d", db.GetDay(), MAANDEN[db.GetMonth()], db.GetYear());
  if (da.GetYear() == db.GetYear() && da.GetMonth() == db.GetMonth())
    return wxString::Format("%d", da.GetDay()) + wxString::FromUTF8("–") + eind;
  return wxString::Format("%d %s", da.GetDay(), MAANDEN[da.GetMonth()]) + wxString::FromUTF8(" – ") + eind;
}

}  // namespace

RoutePaneel::RoutePaneel(wxWindow* ouder, VaarroutePi* plugin)
    : wxPanel(ouder, wxID_ANY), m_plugin(plugin) {
  auto* hoofd = new wxBoxSizer(wxVERTICAL);

  m_titel = new wxStaticText(this, wxID_ANY, "Vaarroute");
  wxFont vet = m_titel->GetFont();
  vet.SetWeight(wxFONTWEIGHT_BOLD);
  m_titel->SetFont(vet);
  hoofd->Add(m_titel, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  m_info = new wxStaticText(this, wxID_ANY, "");
  m_info->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  hoofd->Add(m_info, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  m_keuze = new wxChoice(this, ID_ROUTE);
  hoofd->Add(m_keuze, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  m_redenen = new wxStaticText(this, wxID_ANY, "");
  m_redenen->SetForegroundColour(wxColour(163, 45, 45));
  hoofd->Add(m_redenen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  m_filter = new wxCheckBox(this, ID_FILTER, "Verberg vrije doorvaarten");
  m_filter->SetValue(true);
  hoofd->Add(m_filter, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  m_boom = new wxTreeCtrl(this, ID_BOOM, wxDefaultPosition, wxDefaultSize,
                          wxTR_HAS_BUTTONS | wxTR_HIDE_ROOT | wxTR_LINES_AT_ROOT |
                              wxTR_TWIST_BUTTONS | wxTR_NO_LINES | wxTR_FULL_ROW_HIGHLIGHT);
  int maat = FromDIP(14);
  m_iconen = new wxImageList(maat, maat, true);
  m_iconen->Add(Bolletje(wxColour(226, 75, 74), maat));
  m_iconen->Add(Bolletje(wxColour(239, 159, 39), maat));
  m_iconen->Add(Bolletje(wxColour(127, 119, 221), maat));
  m_iconen->Add(Bolletje(wxColour(179, 179, 179), maat));
  m_iconen->Add(Bolletje(wxColour(24, 95, 165), maat));
  m_iconen->Add(Bolletje(wxNullColour, maat));
  m_boom->SetImageList(m_iconen);
  hoofd->Add(m_boom, 1, wxEXPAND | wxALL, 8);

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  knoppen->Add(new wxButton(this, ID_LAAD, U("Laad reis…")), 1, wxRIGHT, 4);
  knoppen->Add(new wxButton(this, ID_NAAR_ROUTE, "Naar OpenCPN-route"), 1, wxLEFT, 4);
  hoofd->Add(knoppen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* bron = new wxStaticText(
      this, wxID_ANY, U("Hulpmiddel, geen navigatiemiddel · Gegevens: Rijkswaterstaat (CC0)"));
  bron->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  wxFont klein = bron->GetFont();
  klein.SetPointSize(std::max(7, klein.GetPointSize() - 1));
  bron->SetFont(klein);
  hoofd->Add(bron, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);

  SetSizer(hoofd);

  Bind(wxEVT_CHOICE, &RoutePaneel::OnRoute, this, ID_ROUTE);
  Bind(wxEVT_CHECKBOX, &RoutePaneel::OnFilter, this, ID_FILTER);
  Bind(wxEVT_BUTTON, &RoutePaneel::OnLaad, this, ID_LAAD);
  Bind(wxEVT_BUTTON, &RoutePaneel::OnNaarRoute, this, ID_NAAR_ROUTE);
  m_boom->Bind(wxEVT_TREE_SEL_CHANGED, &RoutePaneel::OnSelectie, this);
}

RoutePaneel::~RoutePaneel() { delete m_iconen; }

void RoutePaneel::ToonReis(const Reis* reis) {
  m_reis = reis;
  m_route = 0;
  m_keuze->Clear();
  if (m_reis) {
    for (size_t i = 0; i < m_reis->routes.size(); i++) {
      const Route& r = m_reis->routes[i];
      m_keuze->Append(wxString::Format("Route %c", char('A' + i)) + U(" · ") +
                      Getal(r.km / 1.852, 1) + U(" NM · ") + r.status);
    }
    if (!m_reis->routes.empty()) m_keuze->SetSelection(0);
  }
  m_open_objecten.clear();
  VulKop();
  Bouw();
}

void RoutePaneel::VulKop() {
  if (!m_reis) {
    m_titel->SetLabel("Geen reis geladen");
    m_info->SetLabel(U("Kies ‘Laad reis…’"));
    m_redenen->SetLabel("");
    return;
  }
  m_titel->SetLabel(m_reis->naam);
  m_info->SetLabel(m_reis->schip + U(" · ") + Periode(m_reis->start, m_reis->eind));
  wxString red;
  if (m_route < (int)m_reis->routes.size()) {
    const Route& r = m_reis->routes[m_route];
    for (const auto& x : r.redenen) red += U("✗ ") + x + "\n";
    if (!r.vrij_vanaf.IsEmpty()) red += U("→ weer mogelijk vanaf ") + r.vrij_vanaf;
  }
  m_redenen->SetLabel(red.Trim());
  m_redenen->Wrap(std::max(200, GetClientSize().GetWidth() - 16));
  m_redenen->Show(!red.IsEmpty());
  Layout();
}

wxString RoutePaneel::TijdTot(double km) const {
  double kn = m_sog > 0.5 ? m_sog : 6.0;
  int min = (int)std::lround(km / (kn * 1.852) * 60);
  if (min < 60) return wxString::Format("ca. %d min", min);
  return wxString::Format("ca. %d u %02d", min / 60, min % 60);
}

void RoutePaneel::BewaarStand() {
  for (int d = 0; d < 5; d++)
    if (m_delen[d].IsOk()) m_open[d] = m_boom->IsExpanded(m_delen[d]);
  m_open_objecten.clear();
  for (int d = 0; d < 5; d++) {
    if (!m_delen[d].IsOk()) continue;
    wxTreeItemIdValue c;
    for (auto k = m_boom->GetFirstChild(m_delen[d], c); k.IsOk();
         k = m_boom->GetNextChild(m_delen[d], c)) {
      auto* data = dynamic_cast<ItemData*>(m_boom->GetItemData(k));
      if (data && data->index >= 0 && m_boom->IsExpanded(k))
        m_open_objecten.push_back(data->index);
    }
  }
}

wxTreeItemId RoutePaneel::VoegObjectToe(wxTreeItemId ouder, int i, const wxString& voor,
                                        bool vet) {
  const Object& o = m_reis->routes[m_route].objecten[i];
  int ic = o.laag == 1 ? IC_ROOD : o.laag == 2 ? IC_ORANJE
           : (o.status != "vrij" || o.soort == "sluis") ? IC_PAARS : IC_GRIJS;
  wxString tekst = voor + o.naam;
  auto id = m_boom->AppendItem(ouder, tekst, ic, ic, new ItemData(i));
  if (vet) {
    m_boom->SetItemBold(id, true);
    m_boom->SetItemBackgroundColour(id, wxColour(230, 241, 251));
  }
  if (o.laag == 1) m_boom->SetItemTextColour(id, wxColour(163, 45, 45));
  // eerste regel: wat er aan de hand is; daarna de objectkaart
  wxString eerste = o.melding.IsEmpty() ? o.Samenvatting() : o.melding + U(" · ") + o.Samenvatting();
  m_boom->AppendItem(id, eerste, IC_LEEG, IC_LEEG, new ItemData(-1));
  for (const auto& w : o.wanneer) m_boom->AppendItem(id, w, IC_LEEG, IC_LEEG, new ItemData(-1));
  for (const auto& kv : o.kaart) {
    wxString waarde = kv.second;
    waarde.Replace("\n", " ");
    m_boom->AppendItem(id, kv.first + ": " + waarde, IC_LEEG, IC_LEEG, new ItemData(-1));
  }
  if (std::find(m_open_objecten.begin(), m_open_objecten.end(), i) != m_open_objecten.end())
    m_boom->Expand(id);
  return id;
}

void RoutePaneel::Bouw() {
  if (m_boom->GetRootItem().IsOk()) BewaarStand();
  m_boom->Freeze();
  m_boom->DeleteAllItems();
  for (auto& d : m_delen) d = wxTreeItemId();
  auto wortel = m_boom->AddRoot("reis");
  m_eerstvolgend = -1;
  if (!m_reis || m_route >= (int)m_reis->routes.size()) {
    m_boom->Thaw();
    return;
  }
  const Route& r = m_reis->routes[m_route];
  bool filter = m_filter->GetValue();
  auto zicht = [&](const Object& o) { return !filter || o.VraagtAandacht(); };

  std::vector<int> gep, voor;
  for (int i = 0; i < (int)r.objecten.size(); i++) {
    if (!zicht(r.objecten[i])) continue;
    (r.objecten[i].km < m_km ? gep : voor).push_back(i);
  }

  // 1. Gepasseerd (nieuwste bovenaan)
  m_delen[0] = m_boom->AppendItem(wortel, wxString::Format("%s (%zu)", DEELNAMEN[0], gep.size()));
  for (auto it = gep.rbegin(); it != gep.rend(); ++it) {
    auto id = VoegObjectToe(m_delen[0], *it, "");
    m_boom->SetItemTextColour(id, wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  }

  // 2. Actueel: marifoon + eerstvolgende drie
  m_delen[1] = m_boom->AppendItem(wortel, DEELNAMEN[1]);
  for (const auto& s : r.marifoon) {
    if (m_km >= s.van_km && m_km < s.tot_km) {
      auto id = m_boom->AppendItem(
          m_delen[1],
          "Uitluisteren marifoon " + s.kanaal + U(" · ") + s.naam + U(" · nog ") +
              Getal(s.tot_km - m_km) + " km",
          IC_BLAUW, IC_BLAUW, new ItemData(-1));
      m_boom->SetItemBold(id, true);
      m_boom->AppendItem(id, s.post + (s.telefoon.IsEmpty() ? "" : U(" · tel. ") + s.telefoon),
                         IC_LEEG, IC_LEEG, new ItemData(-1));
    } else if (s.van_km >= m_km && s.van_km - m_km <= 15) {
      m_boom->AppendItem(m_delen[1],
                         "Over " + Getal(s.van_km - m_km) + " km: marifoon " + s.kanaal +
                             U(" · ") + s.naam,
                         IC_BLAUW, IC_BLAUW, new ItemData(-1));
    }
  }
  for (size_t j = 0; j < voor.size() && j < 3; j++) {
    const Object& o = r.objecten[voor[j]];
    wxString kop = Getal(o.km - m_km) + U(" km · ");
    if (j == 0) {
      m_eerstvolgend = voor[0];
      kop = U("▶ ") + kop + TijdTot(o.km - m_km) + U(" · ");
    }
    VoegObjectToe(m_delen[1], voor[j], kop, j == 0);
  }
  if (voor.empty()) m_boom->AppendItem(m_delen[1], "Aangekomen");

  // 3. Rest van de route (met marifoonsectoren op hun plek)
  size_t rest = voor.size() > 3 ? voor.size() - 3 : 0;
  m_delen[2] = m_boom->AppendItem(wortel, wxString::Format("%s (%zu)", DEELNAMEN[2], rest));
  size_t si = 0;
  for (size_t j = 3; j < voor.size(); j++) {
    const Object& o = r.objecten[voor[j]];
    for (; si < r.marifoon.size() && r.marifoon[si].van_km <= o.km; si++) {
      const Sector& s = r.marifoon[si];
      if (s.van_km < m_km) continue;
      m_boom->AppendItem(m_delen[2],
                         Getal(s.van_km - m_km) + U(" km · ") + s.naam + U(" · marifoon ") +
                             s.kanaal + U(" · uitluisteren"),
                         IC_BLAUW, IC_BLAUW, new ItemData(-1));
    }
    VoegObjectToe(m_delen[2], voor[j], Getal(o.km - m_km) + U(" km · "));
  }

  // 4 en 5. Actie nodig / Goed om te weten: altijd zichtbaar, wat nog komt
  for (int laag = 1; laag <= 2; laag++) {
    int d = laag + 2;
    int n = 0;
    m_delen[d] = m_boom->AppendItem(wortel, DEELNAMEN[d]);
    for (int i = 0; i < (int)r.objecten.size(); i++) {
      const Object& o = r.objecten[i];
      if (o.laag != laag || o.km < m_km) continue;
      VoegObjectToe(m_delen[d], i, Getal(o.km - m_km) + U(" km · "));
      n++;
    }
    m_boom->SetItemText(m_delen[d], wxString::Format("%s (%d)", DEELNAMEN[d], n));
    if (laag == 1 && n) m_boom->SetItemTextColour(m_delen[d], wxColour(163, 45, 45));
  }

  for (int d = 0; d < 5; d++) {
    m_boom->SetItemBold(m_delen[d], true);
    if (m_open[d] && m_boom->ItemHasChildren(m_delen[d])) m_boom->Expand(m_delen[d]);
  }
  m_boom->Thaw();
  m_laatst_gebouwd = wxGetLocalTimeMillis();
  m_vorige_eerst = m_eerstvolgend;
}

void RoutePaneel::ZetPositie(double km, double sog_kn, bool op_route) {
  m_sog = sog_kn;
  m_op_route = op_route;
  if (!op_route) return;  // ver van de route: lijst niet laten verspringen
  m_km = km;
  // opnieuw opbouwen als er een object gepasseerd is, of elke 15 s voor afstanden
  bool gepasseerd = false;
  if (m_reis && m_eerstvolgend >= 0 &&
      m_reis->routes[m_route].objecten[m_eerstvolgend].km < km)
    gepasseerd = true;
  if (gepasseerd || wxGetLocalTimeMillis() - m_laatst_gebouwd > 15000) Bouw();
}

void RoutePaneel::OnRoute(wxCommandEvent&) {
  m_route = std::max(0, m_keuze->GetSelection());
  m_open_objecten.clear();
  VulKop();
  Bouw();
  m_plugin->Herteken();
}

void RoutePaneel::OnFilter(wxCommandEvent&) {
  Bouw();
  m_plugin->Herteken();
}

void RoutePaneel::OnLaad(wxCommandEvent&) {
  wxFileDialog dlg(this, "Reis laden", "", "", "Reisbestanden (*.json)|*.json",
                   wxFD_OPEN | wxFD_FILE_MUST_EXIST);
  if (dlg.ShowModal() == wxID_OK) m_plugin->LaadReis(dlg.GetPath(), true);
}

void RoutePaneel::OnNaarRoute(wxCommandEvent&) { m_plugin->MaakOpenCPNRoute(m_route); }

void RoutePaneel::OnSelectie(wxTreeEvent& ev) {
  auto* data = dynamic_cast<ItemData*>(m_boom->GetItemData(ev.GetItem()));
  if (data && data->index >= 0 && m_reis) {
    const Object& o = m_reis->routes[m_route].objecten[data->index];
    m_plugin->SpringNaar(o.lat, o.lon, data->index);
  }
}
