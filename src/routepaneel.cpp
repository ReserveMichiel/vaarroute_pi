// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#include "routepaneel.h"

#include <algorithm>
#include <functional>
#include <cmath>

#include <wx/filedlg.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#include <commctrl.h>
#endif

#include "vaarroute_pi.h"

#define U(s) wxString::FromUTF8(s)

namespace {

enum Icoon { IC_ROOD, IC_ORANJE, IC_PAARS, IC_GRIJS, IC_BLAUW, IC_LEEG };

wxBitmap Bolletje(const wxColour& kleur, int maat) {
  wxBitmap bmp(maat, maat, 32);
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

/// Wat een regel in een lijst voorstelt.
class ItemData : public wxTreeItemData {
public:
  ItemData(int i, int s, int d) : index(i), soort(s), diepte(d) {}
  int index;   // object, sector of deel; -1 voor een gewone regel
  int soort;   // RoutePaneel::Soort
  int diepte;  // voor het afbreken van tekst
};

ItemData* Data(wxTreeCtrl* boom, wxTreeItemId item) {
  return item.IsOk() ? dynamic_cast<ItemData*>(boom->GetItemData(item)) : nullptr;
}

enum { ID_ROUTE = wxID_HIGHEST + 300, ID_FILTER, ID_LAAD, ID_NAAR_ROUTE, ID_GEP, ID_ACT, ID_BOOM,
       ID_BIJWERKEN };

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

const wxColour ROOD(163, 45, 45);
const wxColour ACTUEEL_ACHTERGROND(240, 246, 252);
const wxColour EERST_ACHTERGROND(214, 232, 250);
const wxColour GEKOZEN_ACHTERGROND(228, 222, 255);

}  // namespace

// ---------------------------------------------------------------------------
// Opbouw van het paneel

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
  m_redenen->SetForegroundColour(ROOD);
  hoofd->Add(m_redenen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  m_filter = new wxCheckBox(this, ID_FILTER, "Verberg vrije doorvaarten");
  m_filter->SetValue(true);
  hoofd->Add(m_filter, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  int maat = FromDIP(14);
  m_iconen = new wxImageList(maat, maat, true);
  m_iconen->Add(Bolletje(wxColour(226, 75, 74), maat));
  m_iconen->Add(Bolletje(wxColour(239, 159, 39), maat));
  m_iconen->Add(Bolletje(wxColour(127, 119, 221), maat));
  m_iconen->Add(Bolletje(wxColour(179, 179, 179), maat));
  m_iconen->Add(Bolletje(wxColour(24, 95, 165), maat));
  m_iconen->Add(Bolletje(wxNullColour, maat));

  // 1. Gepasseerde objecten: groeit mee als hij open is
  m_gep = MaakBoom(ID_GEP);
  hoofd->Add(m_gep, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  // 2. Actueel: vast kader, altijd zichtbaar
  m_actueel_kop = new wxStaticText(this, wxID_ANY, "Actueel");
  m_actueel_kop->SetFont(vet);
  hoofd->Add(m_actueel_kop, 0, wxLEFT | wxRIGHT | wxTOP, 8);
  m_act = MaakBoom(ID_ACT);
  m_act->SetBackgroundColour(ACTUEEL_ACHTERGROND);
  hoofd->Add(m_act, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  // 3. De rest: scrolt
  m_boom = MaakBoom(ID_BOOM);
  hoofd->Add(m_boom, 1, wxEXPAND | wxALL, 8);

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  knoppen->Add(new wxButton(this, ID_LAAD, U("Laad reis…")), 1, wxRIGHT, 4);
  knoppen->Add(new wxButton(this, ID_NAAR_ROUTE, "Exporteer als GPX"), 1, wxLEFT, 4);
  hoofd->Add(knoppen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

  auto* status = new wxBoxSizer(wxHORIZONTAL);
  m_gegevens_status = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                       wxST_ELLIPSIZE_END);
  m_gegevens_status->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  status->Add(m_gegevens_status, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
  m_bijwerken = new wxButton(this, ID_BIJWERKEN, "Bijwerken", wxDefaultPosition, wxDefaultSize,
                             wxBU_EXACTFIT);
  status->Add(m_bijwerken, 0, wxALIGN_CENTER_VERTICAL);
  hoofd->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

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
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_plugin->GegevensBijwerken(); }, ID_BIJWERKEN);
  m_timer.SetOwner(this);
  Bind(wxEVT_TIMER, &RoutePaneel::OnTimer, this);
  Bind(wxEVT_SIZE, &RoutePaneel::OnGrootte, this);
}

RoutePaneel::~RoutePaneel() { delete m_iconen; }

wxTreeCtrl* RoutePaneel::MaakBoom(int id) {
  auto* boom = new wxTreeCtrl(this, id, wxDefaultPosition, wxDefaultSize,
                              wxTR_HAS_BUTTONS | wxTR_HIDE_ROOT | wxTR_LINES_AT_ROOT |
                                  wxTR_TWIST_BUTTONS | wxTR_NO_LINES | wxTR_FULL_ROW_HIGHLIGHT);
  boom->SetImageList(m_iconen);
#ifdef __WXMSW__
  // alleen verticaal scrollen; tekst wordt zelf afgebroken
  HWND hwnd = (HWND)boom->GetHWND();
  ::SetWindowLong(hwnd, GWL_STYLE, ::GetWindowLong(hwnd, GWL_STYLE) | TVS_NOHSCROLL);
#endif
  boom->Bind(wxEVT_TREE_SEL_CHANGED, &RoutePaneel::OnSelectie, this);
  boom->Bind(wxEVT_TREE_ITEM_EXPANDED, &RoutePaneel::OnOpenDicht, this);
  boom->Bind(wxEVT_TREE_ITEM_COLLAPSED, &RoutePaneel::OnOpenDicht, this);
  return boom;
}

// ---------------------------------------------------------------------------
// Tekst

wxString RoutePaneel::TijdTot(double km) const {
  double kn = m_sog > 0.5 ? m_sog : 6.0;
  int min = (int)std::lround(std::max(0.0, km) / (kn * 1.852) * 60);
  if (min < 60) return wxString::Format("ca. %d min", min);
  return wxString::Format("ca. %d u %02d", min / 60, min % 60);
}

wxString RoutePaneel::KopTekst(int i, Soort soort) const {
  const Object& o = m_reis->routes[m_route].objecten[i];
  wxString afstand = Getal(std::max(0.0, o.km - m_km)) + " km";
  switch (soort) {
    case KOP_GEPASSEERD: return o.naam;
    case KOP_EERST: return U("▶ ") + afstand + U(" · ") + TijdTot(o.km - m_km) + U(" · ") + o.naam;
    default: return afstand + U(" · ") + o.naam;
  }
}

wxString RoutePaneel::SectorTekst(int i, Soort soort) const {
  const Sector& s = m_reis->routes[m_route].marifoon[i];
  switch (soort) {
    case SECTOR_NU:
      return "Uitluisteren marifoon " + s.kanaal + U(" · nog ") +
             Getal(std::max(0.0, s.tot_km - m_km)) + " km";
    case SECTOR_STRAKS:
      return "Over " + Getal(std::max(0.0, s.van_km - m_km)) + " km: marifoon " + s.kanaal +
             U(" · ") + s.naam;
    default:
      return Getal(std::max(0.0, s.van_km - m_km)) + U(" km · ") + s.naam + U(" · marifoon ") +
             s.kanaal;
  }
}

int RoutePaneel::Beschikbaar(int diepte) const {
  int scroll = wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, m_boom);
  int b = m_boom->GetClientSize().GetWidth() - scroll / 2 -
          (int)m_boom->GetIndent() * (diepte + 1) - FromDIP(14) - FromDIP(16);
  return std::max(FromDIP(80), b);
}

wxArrayString RoutePaneel::Afbreken(const wxString& tekst, int diepte, bool vet) const {
  wxFont f = m_boom->GetFont();
  if (vet) f.SetWeight(wxFONTWEIGHT_BOLD);
  const int max = Beschikbaar(diepte);
  auto breed = [&](const wxString& t) {
    int w = 0, h = 0;
    m_boom->GetTextExtent(t, &w, &h, nullptr, nullptr, &f);
    return w;
  };
  wxArrayString uit;
  wxString regel;
  wxString rest = tekst;
  rest.Replace("\n", " ");
  rest.Replace("\r", "");
  while (!rest.IsEmpty()) {
    size_t p = rest.find(' ');
    wxString woord = p == wxString::npos ? rest : rest.Left(p + 1);
    rest = p == wxString::npos ? wxString() : rest.Mid(p + 1);
    if (breed(regel + woord) <= max) {
      regel += woord;
      continue;
    }
    if (!regel.IsEmpty()) {
      uit.Add(regel.Trim());
      regel.clear();
    }
    while (breed(woord) > max && woord.length() > 1) {  // bijv. een webadres
      size_t n = woord.length();
      while (n > 1 && breed(woord.Left(n)) > max) n--;
      uit.Add(woord.Left(n));
      woord = woord.Mid(n);
    }
    regel = woord;
  }
  if (!regel.Trim().IsEmpty()) uit.Add(regel);
  if (uit.IsEmpty()) uit.Add("");
  return uit;
}

wxString RoutePaneel::Inkorten(const wxString& tekst, int diepte, bool vet) const {
  wxArrayString r = Afbreken(tekst, diepte, vet);
  if (r.size() <= 1) return tekst;
  return r[0] + U("…");
}

void RoutePaneel::VoegRegelsToe(wxTreeCtrl* boom, wxTreeItemId ouder, const wxString& tekst,
                                int diepte) {
  // vervolgregels springen in, zodat zichtbaar is waar een nieuw gegeven begint
  wxArrayString eerste = Afbreken(tekst, diepte);
  if (eerste.size() <= 1) {
    boom->AppendItem(ouder, tekst, IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, diepte));
    return;
  }
  boom->AppendItem(ouder, eerste[0], IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, diepte));
  wxString rest = tekst.Mid(eerste[0].length()).Trim(false);
  for (const auto& r : Afbreken(rest, diepte + 1))
    boom->AppendItem(ouder, "      " + r, IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, diepte));
}

// ---------------------------------------------------------------------------
// Inhoud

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
  m_open_act.clear();
  m_open_sector.clear();
  VulKop();
  Bouw();
}

void RoutePaneel::VulKop() {
  int breed = std::max(FromDIP(150), GetClientSize().GetWidth() - FromDIP(16));
  if (!m_reis) {
    m_titel->SetLabel("Geen reis geladen");
    m_info->SetLabel(U("Kies ‘Laad reis…’"));
    m_redenen->Hide();
    return;
  }
  m_titel->SetLabel(m_reis->naam);
  m_info->SetLabel(m_reis->schip + U(" · ") + Periode(m_reis->start, m_reis->eind));
  m_info->Wrap(breed);
  wxString red;
  if (m_route < (int)m_reis->routes.size()) {
    const Route& r = m_reis->routes[m_route];
    for (const auto& x : r.redenen) red += U("✗ ") + x + "\n";
    if (!r.vrij_vanaf.IsEmpty()) {
      wxDateTime d;
      wxString datum = r.vrij_vanaf;
      if (d.ParseISODate(r.vrij_vanaf))
        datum = wxString::Format("%d %s %d", d.GetDay(), MAANDEN[d.GetMonth()], d.GetYear());
      red += U("→ weer mogelijk vanaf ") + datum;
    }
  }
  m_redenen->SetLabel(red.Trim());
  m_redenen->Wrap(breed);
  m_redenen->Show(!red.IsEmpty());
  Layout();
}

void RoutePaneel::ZetOpen(wxTreeCtrl* boom, wxTreeItemId item, bool open) {
  if (!boom->ItemHasChildren(item)) return;
  if (open)
    boom->Expand(item);
  else
    boom->Collapse(item);
}

wxTreeItemId RoutePaneel::VoegObjectToe(wxTreeCtrl* boom, wxTreeItemId ouder, int i, Soort soort,
                                        int diepte) {
  const Object& o = m_reis->routes[m_route].objecten[i];
  int ic = o.laag == 1 ? IC_ROOD : o.laag == 2 ? IC_ORANJE
           : (o.status != "vrij" || o.soort == "sluis") ? IC_PAARS : IC_GRIJS;
  bool vet = soort == KOP_EERST;
  auto id = boom->AppendItem(ouder, Inkorten(KopTekst(i, soort), diepte, vet), ic, ic,
                             new ItemData(i, soort, diepte));
  if (vet) {
    boom->SetItemBold(id, true);
    boom->SetItemBackgroundColour(id, EERST_ACHTERGROND);
  }
  if (i == m_gekozen) boom->SetItemBackgroundColour(id, GEKOZEN_ACHTERGROND);
  if (soort == KOP_GEPASSEERD)
    boom->SetItemTextColour(id, wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  else if (o.laag == 1)
    boom->SetItemTextColour(id, ROOD);
  // eerste regel: wat er aan de hand is; daarna de objectkaart
  wxString eerste = o.melding.IsEmpty() ? o.Samenvatting() : o.melding + U(" · ") + o.Samenvatting();
  VoegRegelsToe(boom, id, eerste, diepte + 1);
  for (const auto& w : o.wanneer) VoegRegelsToe(boom, id, w, diepte + 1);
  for (const auto& kv : o.kaart) {
    // bedieningstijden staan al per dag hierboven
    if (!o.wanneer.IsEmpty() && kv.first.StartsWith("Bedieningstijden")) continue;
    VoegRegelsToe(boom, id, kv.first + ": " + kv.second, diepte + 1);
  }
  const std::set<int>& open = boom == m_act ? m_open_act : m_open_objecten;
  if (open.count(i)) boom->Expand(id);
  return id;
}

void RoutePaneel::Bouw() {
  m_bezig = true;
  m_eerstvolgend = -1;
  std::vector<int> gep, voor;
  if (m_reis && m_route < (int)m_reis->routes.size()) {
    const Route& r = m_reis->routes[m_route];
    bool filter = m_filter->GetValue();
    for (int i = 0; i < (int)r.objecten.size(); i++) {
      if (filter && !r.objecten[i].VraagtAandacht()) continue;
      (r.objecten[i].km < m_km ? gep : voor).push_back(i);
    }
  }
  for (auto* b : {m_gep, m_act, m_boom}) {
    b->Freeze();
    b->DeleteAllItems();
    b->AddRoot("reis");
  }
  if (m_reis && m_route < (int)m_reis->routes.size()) {
    BouwGepasseerd(gep);
    BouwActueel(voor);
    BouwRest(voor);
  }
  for (auto* b : {m_gep, m_act, m_boom}) b->Thaw();
  m_bezig = false;
  m_laatst_bijgewerkt = wxGetLocalTimeMillis();
  PasHoogtesAan();
}

void RoutePaneel::BouwGepasseerd(const std::vector<int>& gep) {
  auto deel = m_gep->AppendItem(m_gep->GetRootItem(),
                                wxString::Format("Gepasseerde objecten (%zu)", gep.size()), -1,
                                -1, new ItemData(0, DEEL, 1));
  m_gep->SetItemBold(deel, true);
  for (auto it = gep.rbegin(); it != gep.rend(); ++it)  // laatst gepasseerd bovenaan
    VoegObjectToe(m_gep, deel, *it, KOP_GEPASSEERD, 2);
  ZetOpen(m_gep, deel, m_gep_open);
}

void RoutePaneel::BouwActueel(const std::vector<int>& voor) {
  const Route& r = m_reis->routes[m_route];
  auto wortel = m_act->GetRootItem();
  for (int s = 0; s < (int)r.marifoon.size(); s++) {
    const Sector& sec = r.marifoon[s];
    if (m_km >= sec.van_km && m_km < sec.tot_km) {
      auto id = m_act->AppendItem(wortel, Inkorten(SectorTekst(s, SECTOR_NU), 1, true), IC_BLAUW,
                                  IC_BLAUW, new ItemData(s, SECTOR_NU, 1));
      m_act->SetItemBold(id, true);
      VoegRegelsToe(m_act, id, sec.naam, 2);
      VoegRegelsToe(m_act, id,
                    sec.post + (sec.telefoon.IsEmpty() ? "" : U(" · tel. ") + sec.telefoon), 2);
      if (m_open_sector.count(s)) m_act->Expand(id);
    } else if (sec.van_km >= m_km && sec.van_km - m_km <= 15) {
      m_act->AppendItem(wortel, Inkorten(SectorTekst(s, SECTOR_STRAKS), 1), IC_BLAUW, IC_BLAUW,
                        new ItemData(s, SECTOR_STRAKS, 1));
    }
  }
  for (size_t j = 0; j < voor.size() && j < 3; j++) {
    if (j == 0) m_eerstvolgend = voor[0];
    VoegObjectToe(m_act, wortel, voor[j], j == 0 ? KOP_EERST : KOP_AFSTAND, 1);
  }
  if (voor.empty())
    m_act->AppendItem(wortel, "Aangekomen", IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, 1));
}

void RoutePaneel::BouwRest(const std::vector<int>& voor) {
  const Route& r = m_reis->routes[m_route];
  auto wortel = m_boom->GetRootItem();

  // Rest van de route, met marifoonsectoren op hun plek
  size_t aantal = voor.size() > 3 ? voor.size() - 3 : 0;
  auto rest = m_boom->AppendItem(wortel, wxString::Format("Rest van de route (%zu)", aantal), -1,
                                 -1, new ItemData(1, DEEL, 1));
  size_t si = 0;
  for (size_t j = 3; j < voor.size(); j++) {
    const Object& o = r.objecten[voor[j]];
    for (; si < r.marifoon.size() && r.marifoon[si].van_km <= o.km; si++) {
      if (r.marifoon[si].van_km < m_km) continue;
      m_boom->AppendItem(rest, Inkorten(SectorTekst((int)si, SECTOR_LIJST), 2), IC_BLAUW,
                         IC_BLAUW, new ItemData((int)si, SECTOR_LIJST, 2));
    }
    VoegObjectToe(m_boom, rest, voor[j], KOP_AFSTAND, 2);
  }

  // Actie nodig / Goed om te weten: altijd zichtbaar, wat nog komt
  wxTreeItemId delen[3] = {rest};
  for (int laag = 1; laag <= 2; laag++) {
    int n = 0;
    auto deel = m_boom->AppendItem(wortel, "", -1, -1, new ItemData(laag + 1, DEEL, 1));
    for (int i = 0; i < (int)r.objecten.size(); i++) {
      const Object& o = r.objecten[i];
      if (o.laag != laag || o.km < m_km) continue;
      VoegObjectToe(m_boom, deel, i, KOP_AFSTAND, 2);
      n++;
    }
    m_boom->SetItemText(deel, wxString::Format(laag == 1 ? "Actie nodig (%d)"
                                                         : "Goed om te weten (%d)", n));
    if (laag == 1 && n) m_boom->SetItemTextColour(deel, ROOD);
    delen[laag] = deel;
  }
  for (int d = 0; d < 3; d++) {
    m_boom->SetItemBold(delen[d], true);
    ZetOpen(m_boom, delen[d], m_deel_open[d]);
  }
}

// Afstanden en tijden bijwerken zonder iets open of dicht te klappen.
void RoutePaneel::WerkBoomBij(wxTreeCtrl* boom, wxTreeItemId item) {
  wxTreeItemIdValue c;
  for (auto k = boom->GetFirstChild(item, c); k.IsOk(); k = boom->GetNextChild(item, c)) {
    ItemData* d = Data(boom, k);
    if (!d) continue;
    switch (d->soort) {
      case KOP_AFSTAND:
      case KOP_EERST:
        boom->SetItemText(k, Inkorten(KopTekst(d->index, (Soort)d->soort), d->diepte,
                                      d->soort == KOP_EERST));
        break;
      case SECTOR_NU:
      case SECTOR_STRAKS:
      case SECTOR_LIJST:
        boom->SetItemText(k, Inkorten(SectorTekst(d->index, (Soort)d->soort), d->diepte,
                                      d->soort == SECTOR_NU));
        break;
      case DEEL: WerkBoomBij(boom, k); break;
      default: break;
    }
  }
}

void RoutePaneel::WerkAfstandenBij() {
  if (!m_reis) return;
  for (auto* b : {m_act, m_boom}) WerkBoomBij(b, b->GetRootItem());
  m_laatst_bijgewerkt = wxGetLocalTimeMillis();
}

int RoutePaneel::ZichtbareRegels(wxTreeCtrl* boom, wxTreeItemId item) const {
  int n = 0;
  wxTreeItemIdValue c;
  for (auto k = boom->GetFirstChild(item, c); k.IsOk(); k = boom->GetNextChild(item, c)) {
    n++;
    if (boom->ItemHasChildren(k) && boom->IsExpanded(k)) n += ZichtbareRegels(boom, k);
  }
  return n;
}

// De kleine lijsten zo hoog maken als hun inhoud (met een maximum).
void RoutePaneel::PasHoogtesAan() {
  int totaal = GetClientSize().GetHeight();
  auto pas = [&](wxTreeCtrl* boom, double max_deel) {
    int regel = boom->GetCharHeight() + FromDIP(7);
    wxTreeItemIdValue c;
    auto eerste = boom->GetFirstChild(boom->GetRootItem(), c);
    wxRect rect;
    if (eerste.IsOk() && boom->GetBoundingRect(eerste, rect) && rect.height > 4)
      regel = rect.height;
    int regels = std::max(1, ZichtbareRegels(boom, boom->GetRootItem()));
    int h = regels * regel + FromDIP(6);
    int max = std::max(regel * 2, (int)(totaal * max_deel));
    h = std::min(h, max);
    boom->SetMinSize(wxSize(-1, h));
    boom->SetMaxSize(wxSize(-1, h));
  };
  pas(m_gep, 0.30);
  pas(m_act, 0.45);
  Layout();
}

void RoutePaneel::ZetPositie(double km, double sog_kn, bool op_route) {
  m_sog = sog_kn;
  m_op_route = op_route;
  if (!op_route || !m_reis) return;  // ver van de route: lijst niet laten verspringen
  // structuur verandert als er een object gepasseerd is of een sector begint/eindigt
  const Route& r = m_reis->routes[m_route];
  auto sectorstand = [&](double k) {
    int s = 0;
    for (size_t i = 0; i < r.marifoon.size(); i++) {
      const Sector& sec = r.marifoon[i];
      if (k >= sec.van_km && k < sec.tot_km) s = s * 31 + (int)i + 1;
      else if (sec.van_km >= k && sec.van_km - k <= 15) s = s * 31 + 100 + (int)i;
    }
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

// ---------------------------------------------------------------------------
// Gebeurtenissen

void RoutePaneel::OnOpenDicht(wxTreeEvent& ev) {
  if (m_bezig) return;
  auto* boom = dynamic_cast<wxTreeCtrl*>(ev.GetEventObject());
  ItemData* d = boom ? Data(boom, ev.GetItem()) : nullptr;
  if (!d) return;
  bool open = ev.GetEventType() == wxEVT_TREE_ITEM_EXPANDED;
  if (d->soort == DEEL) {
    if (boom == m_gep)
      m_gep_open = open;
    else if (d->index >= 1 && d->index <= 3)
      m_deel_open[d->index - 1] = open;
  } else if (d->soort == SECTOR_NU) {
    if (open) m_open_sector.insert(d->index); else m_open_sector.erase(d->index);
  } else if (d->index >= 0) {
    std::set<int>& set = boom == m_act ? m_open_act : m_open_objecten;
    if (open) set.insert(d->index); else set.erase(d->index);
  }
  if (boom == m_gep || boom == m_act) CallAfter([this] { PasHoogtesAan(); });
}

void RoutePaneel::OnGrootte(wxSizeEvent& ev) {
  ev.Skip();
  int b = GetClientSize().GetWidth();
  if (std::abs(b - m_breedte) > FromDIP(12))
    m_timer.StartOnce(250);
  else
    CallAfter([this] { PasHoogtesAan(); });
}

void RoutePaneel::OnTimer(wxTimerEvent&) {
  m_breedte = GetClientSize().GetWidth();
  VulKop();
  Bouw();
}

void RoutePaneel::OnRoute(wxCommandEvent&) {
  m_route = std::max(0, m_keuze->GetSelection());
  m_open_objecten.clear();
  m_open_act.clear();
  m_open_sector.clear();
  m_gekozen = -1;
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

void RoutePaneel::ZetGegevensStatus(const wxString& tekst, bool bezig) {
  m_gegevens_status->SetLabel(tekst);
  m_gegevens_status->SetToolTip(tekst);
  m_bijwerken->Enable(!bezig);
  Layout();
}

void RoutePaneel::OnNaarRoute(wxCommandEvent&) { m_plugin->ExporteerGPX(m_route); }

// Gekozen object een eigen achtergrond geven (ook zichtbaar zonder focus).
void RoutePaneel::Markeer(wxTreeCtrl* boom, wxTreeItemId item) {
  wxTreeItemIdValue c;
  for (auto k = boom->GetFirstChild(item, c); k.IsOk(); k = boom->GetNextChild(item, c)) {
    ItemData* d = Data(boom, k);
    if (!d) continue;
    if (d->soort == DEEL) {
      Markeer(boom, k);
    } else if (d->soort == KOP_AFSTAND || d->soort == KOP_EERST || d->soort == KOP_GEPASSEERD) {
      wxColour kleur = d->index == m_gekozen ? GEKOZEN_ACHTERGROND
                       : d->soort == KOP_EERST ? EERST_ACHTERGROND
                                               : wxNullColour;
      boom->SetItemBackgroundColour(k, kleur.IsOk() ? kleur : boom->GetBackgroundColour());
    }
  }
}

void RoutePaneel::SelecteerObject(int index) {
  m_gekozen = index;
  for (auto* b : {m_gep, m_act, m_boom}) Markeer(b, b->GetRootItem());
  // zoek de kopregel van het object: eerst in Actueel, dan de rest, dan gepasseerd
  std::function<wxTreeItemId(wxTreeCtrl*, wxTreeItemId)> zoek =
      [&](wxTreeCtrl* boom, wxTreeItemId item) -> wxTreeItemId {
    wxTreeItemIdValue c;
    for (auto k = boom->GetFirstChild(item, c); k.IsOk(); k = boom->GetNextChild(item, c)) {
      ItemData* d = Data(boom, k);
      if (!d) continue;
      if (d->soort == DEEL) {
        auto r = zoek(boom, k);
        if (r.IsOk()) return r;
      } else if (d->index == index &&
                 (d->soort == KOP_AFSTAND || d->soort == KOP_EERST || d->soort == KOP_GEPASSEERD)) {
        return k;
      }
    }
    return wxTreeItemId();
  };
  for (auto* boom : {m_act, m_boom, m_gep}) {
    auto item = zoek(boom, boom->GetRootItem());
    if (!item.IsOk()) continue;
    m_bezig = true;  // niet opnieuw naar het object springen
    // het deel waarin het staat openklappen, het object zelf niet
    auto ouder = boom->GetItemParent(item);
    ItemData* d = Data(boom, ouder);
    if (d && d->soort == DEEL && !boom->IsExpanded(ouder)) {
      boom->Expand(ouder);
      if (boom == m_gep) m_gep_open = true;
      else if (d->index >= 1 && d->index <= 3) m_deel_open[d->index - 1] = true;
    }
    for (auto* ander : {m_act, m_boom, m_gep})
      if (ander != boom) ander->UnselectAll();
    boom->SelectItem(item);
    boom->EnsureVisible(item);
    m_bezig = false;
    PasHoogtesAan();
    return;
  }
}

void RoutePaneel::OnSelectie(wxTreeEvent& ev) {
  if (m_bezig || !m_reis) return;  // niet springen tijdens het opbouwen
  auto* boom = dynamic_cast<wxTreeCtrl*>(ev.GetEventObject());
  ItemData* d = boom ? Data(boom, ev.GetItem()) : nullptr;
  if (!d || d->index < 0) return;
  const Route& r = m_reis->routes[m_route];
  if (d->soort == KOP_AFSTAND || d->soort == KOP_EERST || d->soort == KOP_GEPASSEERD) {
    m_gekozen = d->index;
    for (auto* b : {m_gep, m_act, m_boom}) Markeer(b, b->GetRootItem());
    const Object& o = r.objecten[d->index];
    m_plugin->SpringNaar(o.lat, o.lon, d->index);
  }
}
