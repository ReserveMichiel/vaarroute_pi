// Vaarroute plugin: venster met één LVBHB-ligplek.
// License: GPLv3+
#include "ligplekvenster.h"

#include <algorithm>

#include <wx/display.h>
#include <wx/fileconf.h>
#include <wx/hyperlink.h>
#include <wx/statbmp.h>

#include "ocpn_plugin.h"

#define U(s) wxString::FromUTF8(s)

LigplekVenster* LigplekVenster::s_open = nullptr;

namespace {
const wxColour GRIJS(92, 92, 92);
const wxColour ROOD(179, 38, 30);

wxString Meter(double m) {
  wxString s = wxString::Format("%.2f", m);
  s.Replace(".", ",");
  return s + " m";
}
}  // namespace

LigplekVenster::LigplekVenster(wxWindow* ouder)
    : wxDialog(ouder, wxID_ANY, U("LVBHB-ligplek"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  m_inhoud = new wxScrolledWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
  m_inhoud->SetScrollRate(0, FromDIP(10));
  hoofd->Add(m_inhoud, 1, wxEXPAND);

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  auto knop = [&](const wxString& t, const wxString& tip, std::function<void()> f) {
    auto* b = new wxButton(this, wxID_ANY, t);
    b->SetToolTip(tip);
    b->Bind(wxEVT_BUTTON, [f](wxCommandEvent&) { f(); });
    knoppen->Add(b, 0, wxRIGHT, FromDIP(6));
  };
  auto plek = [this]() -> const Ligplek* { return m_lvbhb ? m_lvbhb->Plek(m_id) : nullptr; };
  knop("Van", U("Vertrek vanaf deze plek"), [this, plek] {
    if (auto* p = plek()) if (m_gebruik) m_gebruik(0, *p);
  });
  knop("Via", U("Via deze plek varen"), [this, plek] {
    if (auto* p = plek()) if (m_gebruik) m_gebruik(1, *p);
  });
  knop("Naar", U("Naar deze plek varen"), [this, plek] {
    if (auto* p = plek()) if (m_gebruik) m_gebruik(2, *p);
  });
  knop(U("Bewaar als plaats…"), U("Overnemen in je eigen plaatsen, met je eigen notitie"),
       [this, plek] {
         if (auto* p = plek()) if (m_bewaar) m_bewaar(*p);
       });
  knoppen->AddStretchSpacer();
  auto* sluit = new wxButton(this, wxID_CLOSE, "Sluit");
  sluit->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Close(); });
  knoppen->Add(sluit, 0);
  hoofd->Add(knoppen, 0, wxEXPAND | wxALL, FromDIP(10));
  SetSizer(hoofd);
  SetEscapeId(wxID_CLOSE);

  // plaats: links naast het paneel, of zoals de schipper het liet
  wxRect vak(-1, -1, FromDIP(400), FromDIP(520));
  if (ouder) {
    wxRect p = ouder->GetScreenRect();
    vak.x = p.x - vak.width - FromDIP(8);
    vak.y = p.y + FromDIP(8);
  }
  if (wxFileConfig* c = GetOCPNConfigObject()) {
    c->SetPath("/PlugIns/Vaarroute/LigplekVenster");
    c->Read("X", &vak.x, vak.x);
    c->Read("Y", &vak.y, vak.y);
    c->Read("B", &vak.width, vak.width);
    c->Read("H", &vak.height, vak.height);
  }
  int scherm = wxDisplay::GetFromPoint(wxPoint(vak.x + vak.width / 2, vak.y + 10));
  wxRect s = wxDisplay(scherm == wxNOT_FOUND ? 0 : scherm).GetClientArea();
  vak.width = std::min(vak.width, s.width);
  vak.height = std::min(vak.height, s.height);
  vak.x = std::max(s.x, std::min(vak.x, s.GetRight() - vak.width));
  vak.y = std::max(s.y, std::min(vak.y, s.GetBottom() - vak.height));
  SetSize(vak);

  Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) {
    Onthoud();
    s_open = nullptr;
    Destroy();
  });
}

LigplekVenster::~LigplekVenster() {
  if (s_open == this) s_open = nullptr;
}

void LigplekVenster::Onthoud() {
  wxFileConfig* c = GetOCPNConfigObject();
  if (!c) return;
  wxRect r = GetScreenRect();
  c->SetPath("/PlugIns/Vaarroute/LigplekVenster");
  c->Write("X", r.x);
  c->Write("Y", r.y);
  c->Write("B", r.width);
  c->Write("H", r.height);
}

void LigplekVenster::Toon(wxWindow* ouder, Lvbhb* lvbhb, long id, double diepgang,
                          const wxString& schip,
                          std::function<void(int, const Ligplek&)> gebruik,
                          std::function<void(const Ligplek&)> bewaar) {
  if (!lvbhb || !lvbhb->Plek(id)) return;
  if (!s_open) s_open = new LigplekVenster(ouder);
  s_open->m_lvbhb = lvbhb;
  s_open->m_id = id;
  s_open->m_diepgang = diepgang;
  s_open->m_schip = schip;
  s_open->m_gebruik = std::move(gebruik);
  s_open->m_bewaar = std::move(bewaar);
  lvbhb->VraagDetails(id, true);
  s_open->Vul();
  s_open->Show();
  s_open->Raise();
}

void LigplekVenster::WerkBij() {
  if (s_open) s_open->Vul();
}

void LigplekVenster::Sluit() {
  if (!s_open) return;
  LigplekVenster* v = s_open;
  s_open = nullptr;
  v->Onthoud();
  v->Hide();
  delete v;  // meteen: na het uitschakelen kan de plugin-DLL al weg zijn
}

void LigplekVenster::Vul() {
  const Ligplek* p = m_lvbhb ? m_lvbhb->Plek(m_id) : nullptr;
  if (!p) return;
  m_inhoud->Freeze();
  m_inhoud->DestroyChildren();
  auto* s = new wxBoxSizer(wxVERTICAL);
  int breed = std::max(FromDIP(200), GetClientSize().GetWidth() - FromDIP(40));
  auto tekst = [&](const wxString& t, const wxColour& kleur, bool vet = false, int extra = 0,
                   int boven = 6) {
    auto* l = new wxStaticText(m_inhoud, wxID_ANY, t);
    if (kleur.IsOk()) l->SetForegroundColour(kleur);
    if (vet || extra) {
      wxFont f = l->GetFont();
      if (vet) f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
      f.SetPointSize(f.GetPointSize() + extra);
      l->SetFont(f);
    }
    l->Wrap(breed);
    s->Add(l, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(boven == 6 ? 6 : boven));
    return l;
  };
  SetTitle(p->naam);

  // kop: icoon en naam
  auto* kop = new wxBoxSizer(wxHORIZONTAL);
  wxBitmap bm = m_lvbhb->Icoon(p->cat, FromDIP(28));
  if (bm.IsOk()) kop->Add(new wxStaticBitmap(m_inhoud, wxID_ANY, bm), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
  auto* naam = new wxStaticText(m_inhoud, wxID_ANY, p->naam);
  wxFont f = naam->GetFont();
  f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
  f.SetPointSize(f.GetPointSize() + 3);
  naam->SetFont(f);
  naam->Wrap(breed - FromDIP(40));
  kop->Add(naam, 1, wxALIGN_CENTER_VERTICAL);
  s->Add(kop, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

  wxString waar = m_lvbhb->CategorieNaam(p->cat);
  if (!p->plaats.IsEmpty()) waar += U(" · ") + p->plaats;
  if (!p->vaarwater.IsEmpty()) waar += U(" · ") + p->vaarwater;
  tekst(waar, GRIJS);

  // diepgang tegen het eigen schip
  if (p->diepgang_cm > 0) {
    double d = p->diepgang_cm / 100.0;
    bool te_diep = m_diepgang > 0 && d < m_diepgang;
    wxString t = U("Maximale diepgang ") + Meter(d);
    if (te_diep) t += U(" · te ondiep voor ") + m_schip + " (" + Meter(m_diepgang) + ")";
    tekst(t, te_diep ? ROOD : wxColour(), te_diep);
  } else {
    tekst(U("Maximale diepgang onbekend"), GRIJS);
  }

  if (!p->beschrijving.IsEmpty()) tekst(p->beschrijving, wxColour(), false, 0, 10);

  // details
  bool actueel = false;
  const LigplekDetails* d = m_lvbhb->Details(m_id, &actueel);
  if (d) {
    auto* g = new wxFlexGridSizer(2, FromDIP(4), FromDIP(10));
    g->AddGrowableCol(1);
    int kolom = FromDIP(110);
    for (const auto& k : d->kenmerken) {
      auto* a = new wxStaticText(m_inhoud, wxID_ANY, k.first);
      a->SetForegroundColour(GRIJS);
      a->SetMinSize(wxSize(kolom, -1));
      a->Wrap(kolom);
      g->Add(a, 0);
      auto* b = new wxStaticText(m_inhoud, wxID_ANY, k.second);
      b->Wrap(std::max(FromDIP(100), breed - kolom - FromDIP(10)));
      g->Add(b, 1, wxEXPAND);
    }
    if (!d->kenmerken.empty()) s->Add(g, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    for (const auto& w : d->websites)
      s->Add(new wxHyperlinkCtrl(m_inhoud, wxID_ANY, w.first, w.second), 0,
             wxLEFT | wxRIGHT | wxTOP, FromDIP(6));
  }
  if (m_lvbhb->DetailsBezig(m_id))
    tekst(U("Details ophalen…"), GRIJS, false, 0, 12);
  else if (!d)
    tekst(U("Details niet beschikbaar (geen internet?)."), GRIJS, false, 0, 12);

  // bron
  s->AddSpacer(FromDIP(14));
  auto* bron = new wxBoxSizer(wxHORIZONTAL);
  auto* b1 = new wxStaticText(m_inhoud, wxID_ANY, U("Bron: "));
  b1->SetForegroundColour(GRIJS);
  bron->Add(b1, 0, wxALIGN_CENTER_VERTICAL);
  bron->Add(new wxHyperlinkCtrl(m_inhoud, wxID_ANY, U("LVBHB · Ligplekken onderweg"),
                                wxString(Lvbhb::SITE) + "/#/map/"),
            0, wxALIGN_CENTER_VERTICAL);
  if (!p->bijgewerkt.IsEmpty()) {
    auto* b2 = new wxStaticText(m_inhoud, wxID_ANY, U(" · bijgewerkt ") + p->bijgewerkt);
    b2->SetForegroundColour(GRIJS);
    bron->Add(b2, 0, wxALIGN_CENTER_VERTICAL);
  }
  s->Add(bron, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));

  m_inhoud->SetSizer(s, true);
  m_inhoud->FitInside();
  m_inhoud->Layout();
  m_inhoud->Thaw();
}
