// Vaarroute plugin: het vastzetbare routepaneel.
// License: GPLv3+
#include "routepaneel.h"

#include <algorithm>
#include <functional>
#include <cmath>

#include <wx/filedlg.h>
#include <wx/dcbuffer.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#include <commctrl.h>
#endif

#include "vaarroute_pi.h"

#define U(s) wxString::FromUTF8(s)

namespace {

enum Icoon { IC_ROOD, IC_ORANJE, IC_PAARS, IC_GRIJS, IC_BLAUW, IC_LEEG, IC_TEAL, IC_SECTOR };

const wxColour SECTOR_BLAUW(24, 95, 165);

/// Icoon voor een stuk vaarweg (marifoonsector): |—|
wxBitmap Streepje(const wxColour& kleur, int maat) {
  wxBitmap bmp(maat, maat, 32);
  wxMemoryDC dc(bmp);
  dc.SetBackground(*wxWHITE_BRUSH);
  dc.Clear();
  int dik = std::max(2, maat / 7);
  dc.SetPen(wxPen(kleur, dik));
  int m = maat / 2, a = 2, b = maat - 3, h = maat / 4;
  dc.DrawLine(a, m, b, m);
  dc.DrawLine(a, m - h, a, m + h + 1);
  dc.DrawLine(b, m - h, b, m + h + 1);
  dc.SelectObject(wxNullBitmap);
  wxImage img = bmp.ConvertToImage();
  img.SetMaskColour(255, 255, 255);
  return wxBitmap(img);
}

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
       ID_BIJWERKEN, ID_PLANKNOP, ID_PLAN, ID_SCHIP, ID_GPS, ID_VIA_WEG, ID_VAARWEG_PLUS,
       ID_VAN_PLEK, ID_NAAR_PLEK, ID_NAAR_BEWAAR, ID_VIA_PLEK, ID_PLEKKEN };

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

/// Legenda onder de lijst: "● actie 10 · ● kruiphoogte 7 · ..."; klikken filtert.
class Legenda : public wxWindow {
public:
  Legenda(wxWindow* ouder, std::function<void(int)> klik)
      : wxWindow(ouder, wxID_ANY), m_klik(std::move(klik)) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, &Legenda::OnPaint, this);
    Bind(wxEVT_LEFT_DOWN, &Legenda::OnKlik, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
      e.Skip();
      Herschik();
    });
    SetCursor(wxCursor(wxCURSOR_HAND));
    SetToolTip(U("Klik om alleen deze soort te tonen; nog eens klikken toont alles."));
  }
  void Zet(const int aantal[4], int actief) {
    for (int i = 0; i < 4; i++) m_aantal[i] = aantal[i];
    m_actief = actief;
    Herschik();
    Refresh();
  }

private:
  wxString Tekst(int i) const {
    static const char* N[4] = {"actie", "kruiphoogte", "goed om te weten", "brug/sluis"};
    return wxString::Format("%s %d", U(N[i]), m_aantal[i]);
  }
  wxColour Kleur(int i) const {
    static const wxColour K[4] = {KLEUR_ACTIE, KLEUR_KRUIP, KLEUR_WETEN, KLEUR_OBJECT};
    return K[i];
  }
  // posities berekenen; over meerdere regels als het niet past
  void Herschik() {
    wxClientDC dc(this);
    dc.SetFont(GetFont());
    int breed = std::max(FromDIP(100), GetClientSize().GetWidth());
    int h = dc.GetCharHeight() + FromDIP(6), x = 0, y = 0, stip = dc.GetCharHeight() * 2 / 3;
    for (int i = 0; i < 4; i++) {
      wxSize t = dc.GetTextExtent(Tekst(i));
      int w = stip + FromDIP(4) + t.x + FromDIP(10);
      if (x > 0 && x + w > breed) {
        x = 0;
        y += h;
      }
      m_vak[i] = wxRect(x, y, w, h);
      x += w;
    }
    int hoogte = y + h;
    if (GetMinSize().GetHeight() != hoogte) {
      SetMinSize(wxSize(FromDIP(100), hoogte));
      if (GetParent()) GetParent()->Layout();
    }
  }
  void OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    dc.SetFont(GetFont());
    int stip = dc.GetCharHeight() * 2 / 3;
    for (int i = 0; i < 4; i++) {
      const wxRect& r = m_vak[i];
      bool uit = m_actief >= 0 && m_actief != i;
      if (m_actief == i) {
        dc.SetPen(wxPen(Kleur(i)));
        dc.SetBrush(wxBrush(wxColour(235, 235, 245)));
        dc.DrawRoundedRectangle(r.x, r.y + 1, r.width - FromDIP(4), r.height - 2, 4);
      }
      wxColour k = uit ? wxColour(200, 200, 200) : Kleur(i);
      dc.SetPen(wxPen(k));
      dc.SetBrush(wxBrush(k));
      int cy = r.y + r.height / 2;
      dc.DrawCircle(r.x + FromDIP(3) + stip / 2, cy, stip / 2);
      dc.SetTextForeground(uit ? wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT)
                               : GetForegroundColour());
      wxString t = Tekst(i);
      dc.DrawText(t, r.x + FromDIP(3) + stip + FromDIP(4), cy - dc.GetTextExtent(t).y / 2);
    }
  }
  void OnKlik(wxMouseEvent& e) {
    for (int i = 0; i < 4; i++)
      if (m_vak[i].Contains(e.GetPosition())) {
        m_klik(m_actief == i ? -1 : i);
        return;
      }
  }
  std::function<void(int)> m_klik;
  int m_aantal[4] = {0, 0, 0, 0};
  int m_actief = -1;
  wxRect m_vak[4];
};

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
// Opbouw van het paneel

RoutePaneel::RoutePaneel(wxWindow* ouder, VaarroutePi* plugin)
    : wxPanel(ouder, wxID_ANY), m_plugin(plugin) {
  auto* hoofd = new wxBoxSizer(wxVERTICAL);

  m_plan_knop = new wxButton(this, ID_PLANKNOP, U("Reis plannen…"));
  hoofd->Add(m_plan_knop, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
  BouwPlanblok(hoofd);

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

  m_rest = new wxStaticText(this, wxID_ANY, "");
  hoofd->Add(m_rest, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  m_redenen = new wxStaticText(this, wxID_ANY, "");
  m_redenen->SetForegroundColour(ROOD);
  hoofd->Add(m_redenen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);

  m_filter = new wxCheckBox(this, ID_FILTER, "Verberg vrije doorvaarten");
  m_filter->SetValue(true);
  hoofd->Add(m_filter, 0, wxLEFT | wxRIGHT | wxTOP, 8);

  int maat = FromDIP(14);
  m_iconen = new wxImageList(maat, maat, true);
  for (const wxColour& k : {KLEUR_ACTIE, KLEUR_KRUIP, KLEUR_OBJECT, wxColour(179, 179, 179),
                            SECTOR_BLAUW, wxNullColour, KLEUR_WETEN})
    m_iconen->Add(Bolletje(k, maat));
  m_iconen->Add(Streepje(SECTOR_BLAUW, maat));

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

  // Gepasseerd en Actueel zitten nu in de ene lijst hieronder
  m_gep->Hide();
  m_actueel_kop->Hide();
  m_act->Hide();

  // marifoonsector waarin je nu vaart: één vaste regel
  m_sector_regel = new wxStaticText(this, wxID_ANY, "");
  m_sector_regel->SetFont(vet);
  m_sector_regel->SetForegroundColour(SECTOR_BLAUW);
  hoofd->Add(m_sector_regel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
  m_sector_regel->Hide();

  // De lijst in vaarvolgorde; met de legenda erboven (klikken filtert)
  m_legenda = new Legenda(this, [this](int soort) {
    m_soort_filter = soort;
    Bouw();
  });
  hoofd->Add(m_legenda, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
  m_boom = MaakBoom(ID_BOOM);
  hoofd->Add(m_boom, 1, wxEXPAND | wxALL, 8);

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  knoppen->Add(new wxButton(this, ID_LAAD, U("Laad reis…")), 1, wxRIGHT, 4);
  knoppen->Add(new wxButton(this, ID_PLEKKEN, U("Plekken…")), 1, wxLEFT | wxRIGHT, 4);
  knoppen->Add(new wxButton(this, ID_NAAR_ROUTE, "Exporteer GPX"), 1, wxLEFT, 4);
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
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    m_planblok->Show(!m_planblok->IsShown());
    VulPlanblok();
    Layout();
    m_plugin->Herteken();
  }, ID_PLANKNOP);
  Bind(wxEVT_BUTTON, &RoutePaneel::OnPlan, this, ID_PLAN);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_plugin->BewerkSchip(); }, ID_SCHIP);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    // actuele positie invullen als de GPS een positie heeft, anders melden
    double lat, lon;
    if (m_plugin->MijnPositie(&lat, &lon)) {
      m_van = PlanPunt();
      m_van.gezet = true;
      m_van.eigen = true;
      m_van.p = LL{lon, lat};
      m_plan_melding->SetLabel("");
      VulPlanblok();
    } else {
      m_van_label->SetLabel("positie onbekend");
      m_plan_melding->SetLabel(U("Positie onbekend: geen GPS-positie ontvangen. Kies de start met rechts klikken op de kaart."));
      m_plan_melding->Wrap(std::max(FromDIP(150), GetClientSize().GetWidth() - FromDIP(24)));
    }
    Layout();
    m_plugin->Herteken();
  }, ID_GPS);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    int i = m_via_lijst->GetSelection();
    if (i == wxNOT_FOUND) i = (int)(m_via.size() + m_via_vaarweg.size()) - 1;
    if (i < 0) return;
    if (i < (int)m_via.size())
      m_via.erase(m_via.begin() + i);
    else if (i - (int)m_via.size() < (int)m_via_vaarweg.size())
      m_via_vaarweg.RemoveAt(i - m_via.size());
    VulPlanblok();
    m_plugin->Herteken();
  }, ID_VIA_WEG);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    wxString n = m_vaarweg_invoer->GetValue().Strip(wxString::both);
    if (n.IsEmpty()) return;
    m_via_vaarweg.Add(n);
    m_vaarweg_invoer->Clear();
    VulPlanblok();
  }, ID_VAARWEG_PLUS);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KiesPlek(0); }, ID_VAN_PLEK);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KiesPlek(2); }, ID_NAAR_PLEK);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KiesPlek(1); }, ID_VIA_PLEK);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_plugin->BeheerPlekken(); }, ID_PLEKKEN);
  Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
    if (!m_naar.gezet) {
      m_plan_melding->SetLabel(U("Kies eerst een eindpunt om te bewaren."));
      Layout();
      return;
    }
    wxString naam;
    if (m_plugin->BewaarPlek(m_naar.p.lat, m_naar.p.lon, &naam)) {
      m_naar.naam = naam;
      VulPlanblok();
    }
  }, ID_NAAR_BEWAAR);
  m_timer.SetOwner(this);
  Bind(wxEVT_TIMER, &RoutePaneel::OnTimer, this);
  Bind(wxEVT_SIZE, &RoutePaneel::OnGrootte, this);
}

RoutePaneel::~RoutePaneel() {
  Afsluiten();
  delete m_iconen;
}

void RoutePaneel::Afsluiten() {
  if (m_dicht) return;
  m_dicht = true;
  m_bezig = true;
  m_reis = nullptr;
  m_timer.Stop();
  DeletePendingEvents();
  Unbind(wxEVT_TIMER, &RoutePaneel::OnTimer, this);
  Unbind(wxEVT_SIZE, &RoutePaneel::OnGrootte, this);
  // Bij het weggooien van een boom stuurt Windows nog selectie- en
  // dichtklapmeldingen; die mogen niet meer bij dit paneel aankomen.
  for (auto* b : {m_gep, m_act, m_boom}) {
    if (!b) continue;
    b->Unbind(wxEVT_TREE_SEL_CHANGED, &RoutePaneel::OnSelectie, this);
    b->Unbind(wxEVT_TREE_ITEM_EXPANDED, &RoutePaneel::OnOpenDicht, this);
    b->Unbind(wxEVT_TREE_ITEM_COLLAPSED, &RoutePaneel::OnOpenDicht, this);
    b->DeleteAllItems();
    b->SetImageList(nullptr);
  }
}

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
  double kn = m_sog > 0.5 ? m_sog : (m_reis ? m_reis->kruissnelheid : 6.0);
  int min = (int)std::lround(std::max(0.0, km) / (kn * 1.852) * 60);
  if (min < 60) return wxString::Format("ca. %d min", min);
  return wxString::Format("ca. %d u %02d", min / 60, min % 60);
}

wxString RoutePaneel::KopTekst(int i, Soort soort) const {
  const Object& o = m_reis->routes[m_route].objecten[i];
  wxString afstand = Afstand(std::max(0.0, o.km - m_km));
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
             Afstand(std::max(0.0, s.tot_km - m_km));
    case SECTOR_STRAKS:
      return "Over " + Afstand(std::max(0.0, s.van_km - m_km)) + ": marifoon " + s.kanaal +
             U(" · ") + s.naam;
    default:
      return Afstand(std::max(0.0, s.van_km - m_km)) + U(" · ") + s.naam + U(" · marifoon ") +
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
                                int diepte, const wxColour& kleur) {
  // vervolgregels springen in, zodat zichtbaar is waar een nieuw gegeven begint
  auto voeg = [&](const wxString& t) {
    auto id = boom->AppendItem(ouder, t, IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, diepte));
    if (kleur.IsOk()) boom->SetItemTextColour(id, kleur);
  };
  if (tekst.Contains("\t")) {  // "label\twaarde": waarde uitlijnen op een vaste kolom
    wxString links = tekst.BeforeFirst('\t'), rechts = tekst.AfterFirst('\t');
    int w = 0, h = 0, sp = 0;
    boom->GetTextExtent(" ", &sp, &h);
    boom->GetTextExtent(links, &w, &h);
    int kolom = FromDIP(92);
    int n = w + 2 * sp <= kolom ? (kolom - w + sp - 1) / std::max(1, sp) : 2;
    voeg(links + wxString(' ', n) + rechts);
    return;
  }
  wxArrayString eerste = Afbreken(tekst, diepte);
  if (eerste.size() <= 1) {
    voeg(tekst);
    return;
  }
  voeg(eerste[0]);
  wxString rest = tekst.Mid(eerste[0].length()).Trim(false);
  for (const auto& r : Afbreken(rest, diepte + 1)) voeg("      " + r);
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
      int open = 0, sluizen = 0;
      for (const auto& o : r.objecten) {
        if (o.status == "open") open++;
        if (o.soort == "sluis") sluizen++;
      }
      m_keuze->Append(wxString::Format("Route %c", char('A' + i)) + U(" · ") +
                      Afstand(r.km) + U(" · ") + Vaartijd(r.km, open, sluizen) +
                      U(" · ") + r.status);
    }
    if (!m_reis->routes.empty()) m_keuze->SetSelection(0);
  }
  m_open_objecten.clear();
  m_open_act.clear();
  m_open_sector.clear();
  m_gekozen = m_gekozen_sector = -1;
  m_soort_filter = -1;
  VulKop();
  Bouw();
}

void RoutePaneel::VulKop() {
  int breed = std::max(FromDIP(150), GetClientSize().GetWidth() - FromDIP(16));
  if (!m_reis) {
    m_titel->SetLabel("Geen reis geladen");
    m_info->SetLabel(U("Plan een reis met ‘Reis plannen…’ hierboven."));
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
  int ic = o.status == "kruip" ? IC_ORANJE : o.laag == 1 ? IC_ROOD : o.laag == 2 ? IC_TEAL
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
  if (!o.melding.IsEmpty())
    VoegRegelsToe(boom, id, o.melding, diepte + 1, o.laag == 1 ? ROOD : wxNullColour);
  wxString samen = o.Samenvatting();
  if (!samen.IsEmpty()) VoegRegelsToe(boom, id, samen, diepte + 1);
  // eerst hoe het bediend wordt, dan de tijden per periode, dan de rest
  for (const auto& kv : o.kaart)
    if (kv.first == "Bediening" || kv.first == "Aanvragen")
      VoegRegelsToe(boom, id, kv.first == "Bediening" ? kv.second : kv.first + ": " + kv.second,
                    diepte + 1);
  for (const auto& w : o.wanneer) VoegRegelsToe(boom, id, w, diepte + 1);
  for (const auto& kv : o.kaart) {
    if (kv.first == "Bediening" || kv.first == "Aanvragen") continue;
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
      const Object& o = r.objecten[i];
      if (filter && !o.VraagtAandacht()) continue;
      if (o.km >= m_km && m_eerstvolgend < 0) m_eerstvolgend = i;  // voor de kaart
      if (m_soort_filter >= 0 && Categorie(o) != m_soort_filter) continue;
      (o.km < m_km ? gep : voor).push_back(i);
    }
  }
  WerkRestBij();
  WerkLegendaBij();
  m_boom->Freeze();
  m_boom->DeleteAllItems();
  m_boom->AddRoot("reis");
  m_actueel_item = wxTreeItemId();
  if (m_reis && m_route < (int)m_reis->routes.size()) BouwLijst(gep, voor);
  m_boom->Thaw();
  m_bezig = false;
  m_laatst_bijgewerkt = wxGetLocalTimeMillis();
  Layout();
  ScrollNaarActueel();
}

// Eén lijst: gepasseerd (grijs), het eerstvolgende object vet, dan de rest;
// marifoonsectoren op hun plek (niet als er op een soort gefilterd wordt).
void RoutePaneel::BouwLijst(const std::vector<int>& gep, const std::vector<int>& voor) {
  const Route& r = m_reis->routes[m_route];
  auto wortel = m_boom->GetRootItem();
  for (int i : gep) VoegObjectToe(m_boom, wortel, i, KOP_GEPASSEERD, 1);
  bool sectoren = m_soort_filter < 0;
  auto sector = [&](size_t si) {
    m_boom->AppendItem(wortel, Inkorten(SectorTekst((int)si, SECTOR_LIJST), 1), IC_SECTOR,
                       IC_SECTOR, new ItemData((int)si, SECTOR_LIJST, 1));
  };
  size_t si = 0;
  for (size_t j = 0; j < voor.size(); j++) {
    const Object& o = r.objecten[voor[j]];
    for (; sectoren && si < r.marifoon.size() && r.marifoon[si].van_km <= o.km; si++)
      if (r.marifoon[si].van_km > m_km) sector(si);
    auto id = VoegObjectToe(m_boom, wortel, voor[j], j == 0 ? KOP_EERST : KOP_AFSTAND, 1);
    if (j == 0) m_actueel_item = id;
  }
  for (; sectoren && si < r.marifoon.size(); si++)
    if (r.marifoon[si].van_km > m_km) sector(si);
  if (voor.empty() && !gep.empty()) {
    double rest = r.km - m_km;
    wxString t = rest > 0.5 ? U("Geen objecten meer · nog ") + Afstand(rest) + U(" tot de bestemming")
                            : wxString("Aangekomen");
    m_actueel_item = m_boom->AppendItem(wortel, t, IC_LEEG, IC_LEEG, new ItemData(-1, DETAIL, 1));
  }
}

// Het eerstvolgende object op de derde regel: twee gepasseerde erboven.
void RoutePaneel::ScrollNaarActueel() {
  if (m_dicht || !m_actueel_item.IsOk()) return;
  wxTreeItemId boven = m_actueel_item;
  for (int n = 0; n < 2; n++) {
    wxTreeItemId vorige = m_boom->GetPrevSibling(boven);
    if (!vorige.IsOk()) break;
    boven = vorige;
  }
  // eerst naar het eind, zodat 'boven' daarna bovenaan komt te staan
  wxTreeItemId laatste = m_boom->GetLastChild(m_boom->GetRootItem());
  if (laatste.IsOk()) m_boom->ScrollTo(laatste);
  m_boom->ScrollTo(boven);
  m_eerste_zichtbaar = m_boom->GetFirstVisibleItem();
  m_zelf_gescrold = 0;
}

// Zelf gescrold? Dan pas na een minuut terug naar het actuele object.
void RoutePaneel::ControleerScroll() {
  if (!m_actueel_item.IsOk()) return;
  wxTreeItemId nu = m_boom->GetFirstVisibleItem();
  if (nu == m_eerste_zichtbaar) {
    m_zelf_gescrold = 0;
    return;
  }
  wxLongLong t = wxGetLocalTimeMillis();
  if (m_zelf_gescrold == 0)
    m_zelf_gescrold = t;
  else if (t - m_zelf_gescrold > 60000)
    ScrollNaarActueel();
}

void RoutePaneel::ZetSectorRegel() {
  wxString t;
  if (m_reis && m_route < (int)m_reis->routes.size())
    for (const auto& sec : m_reis->routes[m_route].marifoon)
      if (m_km >= sec.van_km && m_km < sec.tot_km) {
        if (!t.IsEmpty()) t += "  ";
        t += sec.naam + U(" · VHF ") + sec.kanaal + U(" · nog ") +
             Afstand(std::max(0.0, sec.tot_km - m_km));
      }
  if (t == m_sector_regel->GetLabel() && m_sector_regel->IsShown() == !t.IsEmpty()) return;
  m_sector_regel->SetLabel(t);
  m_sector_regel->Show(!t.IsEmpty());
  Layout();
}

int RoutePaneel::Categorie(const Object& o) {
  if (o.status == "kruip") return 1;
  if (o.laag == 1) return 0;
  if (o.laag == 2) return 2;
  if (o.status != "vrij" || o.soort == "sluis") return 3;
  return -1;
}

void RoutePaneel::WerkLegendaBij() {
  int aantal[4] = {0, 0, 0, 0};
  if (m_reis && m_route < (int)m_reis->routes.size())
    for (const auto& o : m_reis->routes[m_route].objecten) {
      int c = Categorie(o);
      if (c >= 0 && o.km >= m_km) aantal[c]++;
    }
  if (m_legenda) m_legenda->Zet(aantal, m_soort_filter);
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

void RoutePaneel::WerkRestBij() {
  if (m_reis && m_route < (int)m_reis->routes.size()) {
    const Route& r = m_reis->routes[m_route];
    int open = 0, sluizen = 0;
    for (const auto& o : r.objecten) {
      if (o.km < m_km) continue;
      if (o.status == "open") open++;
      if (o.soort == "sluis") sluizen++;
    }
    double rest = std::max(0.0, r.km - m_km);
    m_rest->SetLabel(U("Nog ") + Afstand(rest) + U(" · ") + Vaartijd(rest, open, sluizen) +
                     wxString::Format(U(" · %d bruggen open, %d sluizen"), open, sluizen));
    ZetSectorRegel();
  } else {
    m_rest->SetLabel("");
  }
}

void RoutePaneel::WerkAfstandenBij() {
  WerkRestBij();
  if (!m_reis) return;
  WerkBoomBij(m_boom, m_boom->GetRootItem());
  ControleerScroll();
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
  if (m_dicht) return;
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
  if (m_gep->IsShown()) pas(m_gep, 0.30);
  if (m_act->IsShown()) pas(m_act, 0.45);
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
  if (m_bezig || m_dicht) return;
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
  if (m_dicht) return;
  int b = GetClientSize().GetWidth();
  if (std::abs(b - m_breedte) > FromDIP(12))
    m_timer.StartOnce(250);
  else
    CallAfter([this] { PasHoogtesAan(); });
}

void RoutePaneel::OnTimer(wxTimerEvent&) {
  if (m_dicht) return;
  m_breedte = GetClientSize().GetWidth();
  VulKop();
  Bouw();
}

void RoutePaneel::OnRoute(wxCommandEvent&) {
  m_route = std::max(0, m_keuze->GetSelection());
  m_open_objecten.clear();
  m_open_act.clear();
  m_open_sector.clear();
  m_gekozen = m_gekozen_sector = -1;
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

// ---------------------------------------------------------------------------
// Plannen

void RoutePaneel::BouwPlanblok(wxSizer* hoofd) {
  m_planblok = new wxPanel(this);
  auto* g = new wxFlexGridSizer(2, 4, 6);
  g->AddGrowableCol(1);
  auto label = [&](const char* t) {
    auto* l = new wxStaticText(m_planblok, wxID_ANY, U(t));
    l->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
    g->Add(l, 0, wxALIGN_CENTER_VERTICAL);
  };
  auto rij = [&](wxWindow* a, wxWindow* b, wxWindow* c = nullptr) {
    auto* r = new wxBoxSizer(wxHORIZONTAL);
    r->Add(a, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    if (b) r->Add(b, 0, wxALIGN_CENTER_VERTICAL);
    if (c) r->Add(c, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 4);
    g->Add(r, 1, wxEXPAND);
  };
  auto knop = [&](int id, const char* t) {
    return new wxButton(m_planblok, id, U(t), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
  };

  label("Schip");
  m_schip_label = new wxStaticText(m_planblok, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxST_ELLIPSIZE_END);
  rij(m_schip_label, new wxButton(m_planblok, ID_SCHIP, "Wijzig", wxDefaultPosition, wxDefaultSize,
                                  wxBU_EXACTFIT));
  label("Van");
  m_van_label = new wxStaticText(m_planblok, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                 wxST_ELLIPSIZE_END);
  rij(m_van_label, knop(ID_GPS, "Mijn positie"), knop(ID_VAN_PLEK, "Plek…"));
  label("Naar");
  m_naar_label = new wxStaticText(m_planblok, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                  wxST_ELLIPSIZE_END);
  auto* bewaar = knop(ID_NAAR_BEWAAR, "Bewaar");
  bewaar->SetToolTip(U("Het eindpunt bewaren als plek, met een eigen naam"));
  rij(m_naar_label, knop(ID_NAAR_PLEK, "Plek…"), bewaar);
  label("Via");
  m_via_lijst = new wxListBox(m_planblok, wxID_ANY, wxDefaultPosition, wxSize(-1, FromDIP(54)));
  {
    auto* r = new wxBoxSizer(wxHORIZONTAL);
    r->Add(m_via_lijst, 1, wxEXPAND | wxRIGHT, 4);
    auto* k = new wxBoxSizer(wxVERTICAL);
    k->Add(knop(ID_VIA_PLEK, "+ plek"), 0, wxEXPAND | wxBOTTOM, 4);
    k->Add(knop(ID_VIA_WEG, "Weg"), 0, wxEXPAND);
    r->Add(k, 0);
    g->Add(r, 1, wxEXPAND);
  }
  g->AddSpacer(0);
  m_vaarweg_invoer = new wxTextCtrl(m_planblok, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxTE_PROCESS_ENTER);
  m_vaarweg_invoer->SetHint("vaarweg, bijv. Lek");
  m_vaarweg_invoer->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) {
    wxCommandEvent e(wxEVT_BUTTON, ID_VAARWEG_PLUS);
    ProcessEvent(e);
  });
  rij(m_vaarweg_invoer, new wxButton(m_planblok, ID_VAARWEG_PLUS, "+ vaarweg", wxDefaultPosition,
                                     wxDefaultSize, wxBU_EXACTFIT));
  label("Periode");
  auto* per = new wxBoxSizer(wxHORIZONTAL);
  m_datum_van = new wxDatePickerCtrl(m_planblok, wxID_ANY);
  m_datum_tot = new wxDatePickerCtrl(m_planblok, wxID_ANY);
  m_datum_van->Bind(wxEVT_DATE_CHANGED, [this](wxDateEvent& e) {
    if (m_datum_tot->GetValue() < e.GetDate()) m_datum_tot->SetValue(e.GetDate());
  });
  per->Add(m_datum_van, 1, wxRIGHT, 4);
  per->Add(new wxStaticText(m_planblok, wxID_ANY, "t/m"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
  per->Add(m_datum_tot, 1);
  g->Add(per, 1, wxEXPAND);

  auto* blok = new wxBoxSizer(wxVERTICAL);
  blok->Add(g, 0, wxEXPAND);
  auto* hint = new wxStaticText(m_planblok, wxID_ANY,
                                U("Kies start, via en eind met rechts klikken op de kaart."));
  hint->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  blok->Add(hint, 0, wxTOP, 6);
  m_netwerk_status = new wxStaticText(m_planblok, wxID_ANY, "");
  blok->Add(m_netwerk_status, 0, wxTOP, 4);
  m_plan_melding = new wxStaticText(m_planblok, wxID_ANY, "");
  m_plan_melding->SetForegroundColour(ROOD);
  blok->Add(m_plan_melding, 0, wxEXPAND | wxTOP, 4);
  blok->Add(new wxButton(m_planblok, ID_PLAN, "Plan route"), 0, wxEXPAND | wxTOP, 6);
  m_planblok->SetSizer(blok);
  hoofd->Add(m_planblok, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 8);
  m_planblok->Hide();
  m_van.gps = true;
  m_van.gezet = true;
  VulPlanblok();
}

wxString RoutePaneel::PuntTekst(const PlanPunt& p) const {
  if (!p.gezet) return U("rechts klikken op de kaart of ‘Plek…’");
  if (!p.naam.IsEmpty()) return p.naam;
  if (p.gps) return U("mijn positie (GPS)");
  wxString t = wxString::Format(U("%.4f° N  %.4f° O"), p.p.lat, p.p.lon);
  return p.eigen ? U("mijn positie · ") + t : t;
}

void RoutePaneel::VulPlanblok() {
  if (!m_planblok) return;
  ToonSchip();
  m_van_label->SetLabel(PuntTekst(m_van));
  m_naar_label->SetLabel(PuntTekst(m_naar));
  m_via_lijst->Clear();
  for (size_t i = 0; i < m_via.size(); i++)
    m_via_lijst->Append(wxString::Format("Punt %zu: ", i + 1) + PuntTekst(m_via[i]));
  for (const auto& n : m_via_vaarweg) m_via_lijst->Append("Vaarweg: " + n);
  m_plan_knop->SetLabel(m_planblok->IsShown() ? U("Planning verbergen") : U("Reis plannen…"));
}

void RoutePaneel::ToonSchip() {
  if (!m_schip_label) return;
  const Schip& s = m_plugin->HuidigSchip();
  const wxString maal = U(" × ");
  wxString h = Getal(s.hoogte, 2);
  if (s.KanStrijken()) h += " / " + Getal(s.Laagst(), 2);
  m_schip_label->SetLabel(s.naam + U(" · ") + Getal(s.lengte, 2) + maal + Getal(s.breedte, 2) +
                          maal + h + U(" m · ") + Snelheid(s.kruissnelheid));
  m_schip_label->SetToolTip(s.KanStrijken() ? U("Hoogte / kruiphoogte") : wxString());
}

void RoutePaneel::ZetPlanPunt(int soort, double lat, double lon) {
  PlanPunt p;
  p.gezet = true;
  p.p = LL{lon, lat};
  if (soort == 0)
    m_van = p;
  else if (soort == 1)
    m_via.push_back(p);
  else
    m_naar = p;
  m_planblok->Show();
  m_plan_melding->SetLabel("");
  VulPlanblok();
  Layout();
}

void RoutePaneel::ZetNetwerkStatus(const wxString& tekst) {
  if (!m_netwerk_status) return;
  m_netwerk_status->SetLabel(tekst);
  m_planblok->Layout();
  Layout();
}

void RoutePaneel::ZetVaarwegnamen(const wxArrayString& namen) {
  if (m_vaarweg_invoer) m_vaarweg_invoer->AutoComplete(namen);
}

std::vector<std::pair<int, LL>> RoutePaneel::PlanPunten() const {
  std::vector<std::pair<int, LL>> uit;
  double lat, lon;
  if (m_van.gezet) {
    if (!m_van.gps)
      uit.push_back({0, m_van.p});
    else if (m_plugin->MijnPositie(&lat, &lon))
      uit.push_back({0, LL{lon, lat}});
  }
  for (const auto& v : m_via) uit.push_back({1, v.p});
  if (m_naar.gezet) uit.push_back({2, m_naar.p});
  return uit;
}

void RoutePaneel::KiesPlek(int soort) {
  static const char* T[3] = {"Start: kies een plek", "Via: kies een plek", "Naar: kies een plek"};
  Plek pl;
  if (!m_plugin->KiesPlek(U(T[soort]), &pl)) return;
  PlanPunt p;
  p.gezet = true;
  p.p = LL{pl.lon, pl.lat};
  p.naam = pl.naam;
  if (soort == 0)
    m_van = p;
  else if (soort == 1)
    m_via.push_back(p);
  else
    m_naar = p;
  m_plan_melding->SetLabel("");
  VulPlanblok();
  Layout();
  m_plugin->Herteken();
}

void RoutePaneel::OnPlan(wxCommandEvent&) {
  m_plan_melding->SetLabel("");
  if (m_datum_van->GetValue().GetDateOnly() < wxDateTime::Today()) {
    m_plan_melding->SetLabel(U("Niet mogelijk: datum ligt in het verleden."));
    Layout();
    return;
  }
  LL van;
  if (m_van.gps) {
    double lat, lon;
    if (!m_plugin->MijnPositie(&lat, &lon)) {
      m_plan_melding->SetLabel(U("Geen GPS-positie: kies de start met rechts klikken op de kaart."));
      Layout();
      return;
    }
    van = LL{lon, lat};
  } else {
    van = m_van.p;
  }
  if (!m_naar.gezet) {
    m_plan_melding->SetLabel(U("Kies eerst een eindpunt: rechts klikken op de kaart → ‘eindig hier’."));
    Layout();
    return;
  }
  std::vector<LL> via;
  for (const auto& v : m_via) via.push_back(v.p);
  wxBusyCursor bezig;
  wxString fout = m_plugin->Plan(van, m_naar.p, via, m_via_vaarweg, m_datum_van->GetValue(),
                                 m_datum_tot->GetValue());
  if (m_reis && !m_reis->routes.empty() && (fout.IsEmpty() || fout.StartsWith("Let op"))) {
    m_planblok->Hide();
    VulPlanblok();
    if (!fout.IsEmpty()) m_redenen->SetLabel(fout);
  } else {
    m_plan_melding->SetLabel(fout);
  }
  m_plan_melding->Wrap(std::max(FromDIP(150), GetClientSize().GetWidth() - FromDIP(24)));
  Layout();
}

wxString RoutePaneel::Vaartijd(double km, int bruggen, int sluizen) const {
  double kn = m_reis ? m_reis->kruissnelheid : 6.0;
  if (kn <= 0) kn = 6.0;
  // kruissnelheid + 15 min per brug die open moet + 45 min per sluis
  int min = (int)std::lround(km / (kn * 1.852) * 60 + 15 * bruggen + 45 * sluizen);
  return wxString::Format("ca. %d u %02d", min / 60, min % 60);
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
    } else if (d->soort == SECTOR_NU || d->soort == SECTOR_STRAKS || d->soort == SECTOR_LIJST) {
      boom->SetItemBackgroundColour(k, d->index == m_gekozen_sector ? GEKOZEN_ACHTERGROND
                                                                    : boom->GetBackgroundColour());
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
  m_gekozen_sector = -1;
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
  if (m_bezig || m_dicht || !m_reis) return;  // niet springen tijdens het opbouwen
  auto* boom = dynamic_cast<wxTreeCtrl*>(ev.GetEventObject());
  ItemData* d = boom ? Data(boom, ev.GetItem()) : nullptr;
  if (!d || d->index < 0) return;
  const Route& r = m_reis->routes[m_route];
  if (d->soort == KOP_AFSTAND || d->soort == KOP_EERST || d->soort == KOP_GEPASSEERD) {
    m_gekozen = d->index;
    m_gekozen_sector = -1;
    for (auto* b : {m_gep, m_act, m_boom}) Markeer(b, b->GetRootItem());
    const Object& o = r.objecten[d->index];
    m_plugin->SpringNaar(o.lat, o.lon, d->index);
  } else if (d->soort == SECTOR_NU || d->soort == SECTOR_STRAKS || d->soort == SECTOR_LIJST) {
    if (d->index >= (int)r.marifoon.size()) return;
    m_gekozen = -1;
    m_gekozen_sector = d->index;
    for (auto* b : {m_gep, m_act, m_boom}) Markeer(b, b->GetRootItem());
    // naar het begin van de sector (of de huidige positie als je er al in zit)
    auto ll = r.PuntOpKm(std::max(r.marifoon[d->index].van_km, m_km));
    m_plugin->SpringNaar(ll.first, ll.second, -1);
  }
}

void RoutePaneel::SelecteerSector(int index) {
  m_gekozen = -1;
  m_gekozen_sector = index;
  for (auto* b : {m_gep, m_act, m_boom}) Markeer(b, b->GetRootItem());
  for (auto* boom : {m_act, m_boom}) {
    std::function<wxTreeItemId(wxTreeItemId)> zoek = [&](wxTreeItemId item) -> wxTreeItemId {
      wxTreeItemIdValue c;
      for (auto k = boom->GetFirstChild(item, c); k.IsOk(); k = boom->GetNextChild(item, c)) {
        ItemData* d = Data(boom, k);
        if (!d) continue;
        if (d->soort == DEEL) {
          auto r = zoek(k);
          if (r.IsOk()) return r;
        } else if (d->index == index && (d->soort == SECTOR_NU || d->soort == SECTOR_STRAKS ||
                                         d->soort == SECTOR_LIJST)) {
          return k;
        }
      }
      return wxTreeItemId();
    };
    auto item = zoek(boom->GetRootItem());
    if (!item.IsOk()) continue;
    m_bezig = true;
    auto ouder = boom->GetItemParent(item);
    ItemData* d = Data(boom, ouder);
    if (d && d->soort == DEEL && !boom->IsExpanded(ouder)) {
      boom->Expand(ouder);
      m_deel_open[0] = true;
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
