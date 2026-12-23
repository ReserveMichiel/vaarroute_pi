// Vaarroute plugin: zelf getekende onderdelen van het paneel.
// License: GPLv3+
#include "ui.h"

#include <set>

#include <algorithm>
#include <cmath>
#include <memory>

#include <wx/dcbuffer.h>
#include <wx/graphics.h>

#define U(s) wxString::FromUTF8(s)

namespace ui {

int Categorie(const Object& o) {
  if (o.NtsErnst() >= 2) return 0;  // stremming gaat voor kruiphoogte
  if (o.status == "kruip") return 1;
  if (o.laag == 1) return 0;
  if (o.laag == 2) return 2;
  if (o.status != "vrij" || o.soort == "sluis") return 3;
  return -1;
}

wxColour KleurVan(int c) {
  switch (c) {
    case 0: return ACTIE;
    case 1: return KRUIP;
    case 2: return LETOP;
    case 3: return DOORVAART;
    default: return wxColour(170, 170, 170);
  }
}

namespace {

wxColour Achtergrond(wxWindow* w) {
  wxWindow* p = w->GetParent();
  return p ? p->GetBackgroundColour() : ACHTERGROND;
}

/// Tekst afbreken op een breedte (in beeldpunten) bij spaties.
wxArrayString Afbreken(wxDC& dc, const wxString& tekst, int breedte) {
  wxArrayString uit;
  for (const wxString& alinea : wxSplit(tekst, '\n')) {
    wxString regel;
    for (const wxString& woord : wxSplit(alinea, ' ')) {
      if (woord.IsEmpty()) continue;
      wxString proef = regel.IsEmpty() ? woord : regel + " " + woord;
      if (!regel.IsEmpty() && dc.GetTextExtent(proef).x > breedte) {
        uit.Add(regel);
        regel = woord;
      } else {
        regel = proef;
      }
    }
    uit.Add(regel);
  }
  if (uit.IsEmpty()) uit.Add("");
  return uit;
}

wxString Inkorten(wxDC& dc, const wxString& t, int breedte) {
  if (dc.GetTextExtent(t).x <= breedte) return t;
  wxString s = t;
  while (s.length() > 1 && dc.GetTextExtent(s + U("…")).x > breedte) s.RemoveLast();
  return s + U("…");
}

void Boog(wxGraphicsPath& p, double cx, double cy, double r, double van, double tot) {
  const int n = 24;
  for (int i = 0; i <= n; i++) {
    double a = (van + (tot - van) * i / n) * 3.14159265358979 / 180.0;
    p.AddLineToPoint(cx + r * std::cos(a), cy + r * std::sin(a));
  }
}

}  // namespace

// ---------------------------------------------------------------------------

void TekenIcoon(wxGraphicsContext* gc, Icoon icoon, double x, double y, double maat,
                const wxColour& kleur) {
  if (icoon == Icoon::GEEN) return;
  double s = maat / 24.0;
  auto P = [&](double a, double b) { return wxPoint2DDouble(x + a * s, y + b * s); };
  gc->SetPen(gc->CreatePen(wxGraphicsPenInfo(kleur, std::max(1.4, 2.0 * s)).Cap(wxCAP_ROUND).Join(wxJOIN_ROUND)));
  gc->SetBrush(*wxTRANSPARENT_BRUSH);
  wxGraphicsPath p = gc->CreatePath();
  auto lijn = [&](std::initializer_list<std::pair<double, double>> pts, bool dicht) {
    bool eerste = true;
    for (auto& q : pts) {
      wxPoint2DDouble v = P(q.first, q.second);
      if (eerste)
        p.MoveToPoint(v);
      else
        p.AddLineToPoint(v);
      eerste = false;
    }
    if (dicht) p.CloseSubpath();
  };
  switch (icoon) {
    case Icoon::SPELD: {
      wxPoint2DDouble start = P(12, 21);
      p.MoveToPoint(start);
      p.AddLineToPoint(P(12 - 6 * 0.71, 10 + 6 * 0.71));
      Boog(p, x + 12 * s, y + 10 * s, 6.5 * s, 135, 405);
      p.CloseSubpath();
      p.AddCircle(x + 12 * s, y + 10 * s, 2.3 * s);
      break;
    }
    case Icoon::BLADWIJZER: lijn({{6, 3}, {18, 3}, {18, 21}, {12, 17}, {6, 21}}, true); break;
    case Icoon::BEWAAR:
      lijn({{6, 3}, {18, 3}, {18, 21}, {12, 17}, {6, 21}}, true);
      lijn({{12, 7}, {12, 13}}, false);
      lijn({{9, 10}, {15, 10}}, false);
      break;
    case Icoon::MEER:
      gc->SetBrush(wxBrush(kleur));
      gc->SetPen(*wxTRANSPARENT_PEN);
      for (double cx : {5.0, 12.0, 19.0}) gc->DrawEllipse(x + (cx - 1.8) * s, y + 10.2 * s, 3.6 * s, 3.6 * s);
      return;
    case Icoon::RICHTKRUIS:
      p.AddCircle(x + 12 * s, y + 12 * s, 7.5 * s);
      p.AddCircle(x + 12 * s, y + 12 * s, 2.5 * s);
      lijn({{12, 1}, {12, 5}}, false);
      lijn({{12, 19}, {12, 23}}, false);
      lijn({{1, 12}, {5, 12}}, false);
      lijn({{19, 12}, {23, 12}}, false);
      break;
    case Icoon::GPS: lijn({{3, 11}, {21, 3}, {13, 21}, {11, 13}}, true); break;
    case Icoon::SLUIT:
      lijn({{6, 6}, {18, 18}}, false);
      lijn({{18, 6}, {6, 18}}, false);
      break;
    case Icoon::PLUS:
      lijn({{12, 5}, {12, 19}}, false);
      lijn({{5, 12}, {19, 12}}, false);
      break;
    case Icoon::ROUTE:  // twee knooppunten met een route ertussen, en een potloodje
      p.AddCircle(x + 5.5 * s, y + 18.5 * s, 2.3 * s);
      p.AddCircle(x + 18.5 * s, y + 7.5 * s, 2.3 * s);
      lijn({{7.4, 17.1}, {12, 11.5}, {16.3, 8.6}}, false);
      lijn({{3.5, 9.5}, {8.5, 4.5}, {10.5, 6.5}, {5.5, 11.5}, {3.5, 11.5}}, true);
      break;
    case Icoon::WIS:  // gum
      lijn({{4, 15}, {13, 6}, {20, 13}, {14, 19}, {8, 19}}, true);
      lijn({{8.5, 10.5}, {15.5, 17.5}}, false);
      break;
    case Icoon::TERUG: lijn({{15, 5}, {8, 12}, {15, 19}}, false); break;
    default: break;
  }
  gc->StrokePath(p);
}

int VhfBreedte(wxDC& dc, const wxString& kanaal) {
  wxFont f = dc.GetFont();
  wxFont klein = f;
  klein.SetWeight(wxFONTWEIGHT_BOLD);
  klein.SetPointSize(std::max(7, f.GetPointSize() - 1));
  dc.SetFont(klein);
  int w = dc.GetTextExtent("VHF " + kanaal).x + 10;
  dc.SetFont(f);
  return w;
}

int TekenVhf(wxDC& dc, const wxString& kanaal, int x, int ym, bool omgekeerd) {
  wxFont f = dc.GetFont();
  wxFont klein = f;
  klein.SetWeight(wxFONTWEIGHT_BOLD);
  klein.SetPointSize(std::max(7, f.GetPointSize() - 1));
  dc.SetFont(klein);
  wxString t = "VHF " + kanaal;
  wxSize ts = dc.GetTextExtent(t);
  int w = ts.x + 10, h = ts.y + 2;
  wxColour k = omgekeerd ? *wxWHITE : BLAUW;
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::CreateFromUnknownDC(dc));
  if (gc) {
    gc->SetPen(wxPen(k, 2));
    gc->SetBrush(*wxTRANSPARENT_BRUSH);
    gc->DrawRoundedRectangle(x + 1, ym - h / 2.0, w - 2, h, 3);
  } else {
    dc.SetPen(wxPen(k, 2));
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    dc.DrawRoundedRectangle(x + 1, ym - h / 2, w - 2, h, 3);
  }
  dc.SetTextForeground(k);
  dc.DrawText(t, x + 5, ym - ts.y / 2);
  dc.SetFont(f);
  return w;
}

// ---------------------------------------------------------------------------
// Knop

Knop::Knop(wxWindow* ouder, int id, const wxString& tekst, Icoon icoon, int stijl,
           const wxString& tip)
    : wxWindow(ouder, id), m_tekst(tekst), m_icoon(icoon), m_stijl(stijl) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  if (!tip.IsEmpty()) SetToolTip(tip);
  Bind(wxEVT_PAINT, &Knop::OnPaint, this);
  if (m_stijl != 4) {
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) {
      m_over = true;
      Refresh();
    });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) {
      m_over = false;
      Refresh();
    });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
      if (!GetClientRect().Contains(e.GetPosition())) return;
      wxCommandEvent ev(wxEVT_BUTTON, GetId());
      ev.SetEventObject(this);
      ProcessWindowEvent(ev);
    });
  }
}

void Knop::ZetTekst(const wxString& t) {
  m_tekst = t;
  InvalidateBestSize();
  Refresh();
}

void Knop::ZetActief(bool aan) {
  m_actief = aan;
  Refresh();
}

wxSize Knop::DoGetBestSize() const {
  wxClientDC dc(const_cast<Knop*>(this));
  wxFont f = GetFont();
  if (m_stijl == 1 || m_stijl == 2 || m_stijl == 3) f.SetWeight(wxFONTWEIGHT_BOLD);
  dc.SetFont(f);
  int h = FromDIP(m_stijl == 5 ? 26 : m_stijl == 3 ? 24 : 34);
  int w = 0;
  if (m_icoon != Icoon::GEEN) w += FromDIP(m_tekst.IsEmpty() ? 34 : 26);
  if (!m_tekst.IsEmpty()) w += dc.GetTextExtent(m_tekst).x + FromDIP(m_stijl == 3 ? 4 : 20);
  if (m_stijl == 5) w += FromDIP(18);
  if (m_stijl == 4) w = FromDIP(60);
  return wxSize(w, h);
}

void Knop::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  dc.SetBackground(wxBrush(Achtergrond(this)));
  dc.Clear();
  wxSize sz = GetClientSize();
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
  if (!gc) return;
  wxColour vul, rand, tekst = TEKST;
  switch (m_stijl) {
    case 1: vul = m_over ? wxColour(24, 80, 140) : BLAUW; tekst = *wxWHITE; break;
    case 2: vul = m_over ? wxColour(238, 244, 251) : *wxWHITE; rand = BLAUW; tekst = BLAUW; break;
    case 3: tekst = m_over ? wxColour(18, 60, 105) : BLAUW; break;
    case 4: vul = *wxWHITE; rand = wxColour(214, 214, 214); break;
    case 5: vul = m_over ? wxColour(214, 226, 240) : wxColour(232, 238, 246); tekst = wxColour(31, 63, 102); break;
    default: vul = m_actief ? wxColour(255, 236, 180) : m_over ? wxColour(222, 222, 222) : wxColour(236, 236, 236); break;
  }
  double r = m_stijl == 5 ? sz.y / 2.0 : FromDIP(6);
  if (vul.IsOk()) {
    gc->SetBrush(wxBrush(vul));
    gc->SetPen(rand.IsOk() ? wxPen(rand, 1) : *wxTRANSPARENT_PEN);
    gc->DrawRoundedRectangle(0.5, 0.5, sz.x - 1, sz.y - 1, r);
  }
  int x = 0;
  if (m_icoon != Icoon::GEEN) {
    double m = FromDIP(18);
    double ix = m_tekst.IsEmpty() ? (sz.x - m) / 2 : FromDIP(8);
    TekenIcoon(gc.get(), m_icoon, ix, (sz.y - m) / 2, m, m_stijl == 1 ? *wxWHITE : tekst);
    x = (int)(ix + m);
  }
  if (!m_tekst.IsEmpty()) {
    wxFont f = GetFont();
    if (m_stijl == 1 || m_stijl == 2 || m_stijl == 3) f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
    dc.SetFont(f);
    dc.SetTextForeground(tekst);
    int ruimte = sz.x - x - FromDIP(m_stijl == 5 ? 26 : m_stijl == 3 ? 2 : 10);
    wxString t = Inkorten(dc, m_tekst, std::max(10, ruimte));
    wxSize ts = dc.GetTextExtent(t);
    int tx = m_stijl == 4 ? FromDIP(10)
             : m_stijl == 5 ? FromDIP(10)
             : m_icoon != Icoon::GEEN ? x + FromDIP(6)
                                      : (sz.x - ts.x) / 2;
    if (m_stijl == 3) tx = FromDIP(2);
    dc.DrawText(t, tx, (sz.y - ts.y) / 2);
    if (m_stijl == 5) {  // kruisje
      double m = FromDIP(10);
      TekenIcoon(gc.get(), Icoon::SLUIT, sz.x - FromDIP(18), (sz.y - m) / 2, m, tekst);
    }
  }
}

// ---------------------------------------------------------------------------
// SectorBalk

SectorBalk::SectorBalk(wxWindow* ouder) : wxWindow(ouder, wxID_ANY) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  Bind(wxEVT_PAINT, &SectorBalk::OnPaint, this);
}

void SectorBalk::Zet(const wxString& naam, const wxString& kanaal, const wxString& rechts) {
  m_naam = naam;
  m_kanaal = kanaal;
  m_rechts = rechts;
  Refresh();
}

wxSize SectorBalk::DoGetBestSize() const { return wxSize(FromDIP(100), FromDIP(36)); }

void SectorBalk::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  dc.SetBackground(wxBrush(Achtergrond(this)));
  dc.Clear();
  wxSize sz = GetClientSize();
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
  if (gc) {
    gc->SetBrush(wxBrush(BLAUW));
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
  }
  dc.SetFont(GetFont());
  int ym = sz.y / 2, x = FromDIP(10);
  x += TekenVhf(dc, m_kanaal, x, ym, true) + FromDIP(10);
  wxFont vet = GetFont();
  vet.SetWeight(wxFONTWEIGHT_SEMIBOLD);
  dc.SetFont(vet);
  dc.SetTextForeground(*wxWHITE);
  int rw = dc.GetTextExtent(m_rechts).x;
  wxString n = Inkorten(dc, m_naam, sz.x - x - rw - FromDIP(20));
  dc.DrawText(n, x, ym - dc.GetCharHeight() / 2);
  dc.SetFont(GetFont());
  dc.SetTextForeground(wxColour(220, 232, 245));
  dc.DrawText(m_rechts, sz.x - FromDIP(10) - dc.GetTextExtent(m_rechts).x,
              ym - dc.GetCharHeight() / 2);
}

// ---------------------------------------------------------------------------
// Legenda

Legenda::Legenda(wxWindow* ouder, std::function<void(int)> klik)
    : wxWindow(ouder, wxID_ANY), m_klik(std::move(klik)) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  Bind(wxEVT_PAINT, &Legenda::OnPaint, this);
  Bind(wxEVT_LEFT_DOWN, &Legenda::OnKlik, this);
  Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
    e.Skip();
    Herschik();
  });
  SetCursor(wxCursor(wxCURSOR_HAND));
  SetToolTip(U("Klik om deze soort te verbergen of weer te tonen."));
}

void Legenda::Zet(const int aantal[N], const bool aan[N]) {
  for (int i = 0; i < N; i++) {
    m_aantal[i] = aantal[i];
    m_aan[i] = aan[i];
  }
  Herschik();
  Refresh();
}

wxString Legenda::Tekst(int i) const {
  static const char* T[N] = {"actie", "kruiphoogte", "let op", "doorvaart", "vrij"};
  return wxString::Format("%s %d", U(T[i]), m_aantal[i]);
}

void Legenda::Herschik() {
  wxClientDC dc(this);
  dc.SetFont(GetFont());
  int breed = std::max(FromDIP(100), GetClientSize().GetWidth());
  int h = dc.GetCharHeight() + FromDIP(6), x = 0, y = 0, stip = FromDIP(10);
  for (int i = 0; i < N; i++) {
    int w = stip + FromDIP(5) + dc.GetTextExtent(Tekst(i)).x + FromDIP(14);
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

void Legenda::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  dc.SetBackground(wxBrush(Achtergrond(this)));
  dc.Clear();
  dc.SetFont(GetFont());
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
  int stip = FromDIP(10);
  for (int i = 0; i < N; i++) {
    const wxRect& r = m_vak[i];
    int cy = r.y + r.height / 2;
    wxColour k = i == 4 ? wxColour(170, 170, 170) : KleurVan(i);
    if (gc) {
      if (m_aan[i]) {  // aan: vol bolletje
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(k));
      } else {  // uit: alleen een rand
        gc->SetPen(wxPen(wxColour(190, 190, 190), std::max(1, FromDIP(1))));
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
      }
      gc->DrawEllipse(r.x + FromDIP(4), cy - stip / 2.0, stip, stip);
    }
    dc.SetTextForeground(m_aan[i] ? wxColour(68, 68, 68) : LICHTGRIJS);
    dc.DrawText(Tekst(i), r.x + FromDIP(4) + stip + FromDIP(5), cy - dc.GetCharHeight() / 2);
  }
}

void Legenda::OnKlik(wxMouseEvent& e) {
  for (int i = 0; i < N; i++)
    if (m_vak[i].Contains(e.GetPosition())) {
      m_klik(i);
      return;
    }
}

// ---------------------------------------------------------------------------
// RouteKaart

RouteKaart::RouteKaart(wxWindow* ouder, const wxString& titel, const wxString& maten,
                       const std::vector<std::pair<wxColour, wxString>>& punten,
                       const wxString& rood, std::function<void()> klik,
                       std::function<void()> dubbel)
    : wxWindow(ouder, wxID_ANY),
      m_titel(titel),
      m_maten(maten),
      m_rood(rood),
      m_punten(punten),
      m_klik(std::move(klik)),
      m_dubbel(std::move(dubbel)) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  SetCursor(wxCursor(wxCURSOR_HAND));
  Bind(wxEVT_PAINT, &RouteKaart::OnPaint, this);
  Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
    if (m_klik) m_klik();
  });
  // dubbelklik: kiezen en meteen starten (na afloop, het kaartje kan verdwijnen)
  Bind(wxEVT_LEFT_DCLICK, [this](wxMouseEvent&) {
    if (m_dubbel) CallAfter([f = m_dubbel] { f(); });
  });
  Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) {
    m_over = true;
    Refresh();
  });
  Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) {
    m_over = false;
    Refresh();
  });
  Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
    e.Skip();
    int h = Hoogte(e.GetSize().GetWidth());
    if (GetMinSize().GetHeight() != h) {
      SetMinSize(wxSize(-1, h));
      if (GetParent()) GetParent()->Layout();
    }
    Refresh();
  });
}

void RouteKaart::ZetGekozen(bool g) {
  m_gekozen = g;
  Refresh();
}

wxSize RouteKaart::DoGetBestSize() const { return wxSize(FromDIP(200), Hoogte(FromDIP(300))); }

int RouteKaart::Hoogte(int breedte) const {
  wxClientDC dc(const_cast<RouteKaart*>(this));
  dc.SetFont(GetFont());
  int ch = dc.GetCharHeight(), x = 0, regels = 1, ruimte = breedte - FromDIP(24);
  for (const auto& p : m_punten) {
    int w = FromDIP(13) + dc.GetTextExtent(p.second).x + FromDIP(12);
    if (x > 0 && x + w > ruimte) {
      x = 0;
      regels++;
    }
    x += w;
  }
  int h = FromDIP(10) + ch + FromDIP(4) + (m_punten.empty() ? 0 : regels * (ch + FromDIP(2)));
  if (!m_rood.IsEmpty()) h += (int)Afbreken(dc, m_rood, ruimte).size() * ch + FromDIP(4);
  return h + FromDIP(10);
}

void RouteKaart::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  dc.SetBackground(wxBrush(Achtergrond(this)));
  dc.Clear();
  wxSize sz = GetClientSize();
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
  if (!gc) return;
  gc->SetBrush(wxBrush(m_over && !m_gekozen ? wxColour(246, 249, 253) : *wxWHITE));
  gc->SetPen(m_gekozen ? wxPen(BLAUW, 2) : wxPen(wxColour(224, 224, 224), 1));
  gc->DrawRoundedRectangle(1, 1, sz.x - 2, sz.y - 2, FromDIP(8));
  int x0 = FromDIP(12), y = FromDIP(10);
  wxFont vet = GetFont();
  vet.SetWeight(wxFONTWEIGHT_BOLD);
  dc.SetFont(vet);
  dc.SetTextForeground(TEKST);
  dc.DrawText(m_titel, x0, y);
  int tx = x0 + dc.GetTextExtent(m_titel).x + FromDIP(8);
  dc.SetFont(GetFont());
  dc.DrawText(m_maten, tx, y);
  if (m_gekozen) {
    dc.SetFont(vet);
    dc.SetTextForeground(BLAUW);
    wxString g = "gekozen";
    dc.DrawText(g, sz.x - FromDIP(12) - dc.GetTextExtent(g).x, y);
    dc.SetFont(GetFont());
  }
  int ch = dc.GetCharHeight();
  y += ch + FromDIP(4);
  int x = 0, ruimte = sz.x - FromDIP(24);
  for (const auto& p : m_punten) {
    int w = FromDIP(13) + dc.GetTextExtent(p.second).x + FromDIP(12);
    if (x > 0 && x + w > ruimte) {
      x = 0;
      y += ch + FromDIP(2);
    }
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(p.first));
    double d = FromDIP(8);
    gc->DrawEllipse(x0 + x, y + (ch - d) / 2, d, d);
    dc.SetTextForeground(wxColour(68, 68, 68));
    dc.DrawText(p.second, x0 + x + FromDIP(13), y);
    x += w;
  }
  if (!m_punten.empty()) y += ch + FromDIP(4);
  if (!m_rood.IsEmpty()) {
    dc.SetTextForeground(ROOD_TEKST);
    for (const auto& r : Afbreken(dc, m_rood, ruimte)) {
      dc.DrawText(r, x0, y);
      y += ch;
    }
  }
}

// ---------------------------------------------------------------------------
// ObjectLijst

ObjectLijst::ObjectLijst(wxWindow* ouder, std::function<void(const Rij&)> gekozen)
    : wxVScrolledWindow(ouder, wxID_ANY), m_gekozen_fn(std::move(gekozen)) {
  SetBackgroundStyle(wxBG_STYLE_PAINT);
  SetBackgroundColour(ACHTERGROND);
  Bind(wxEVT_PAINT, &ObjectLijst::OnPaint, this);
  Bind(wxEVT_LEFT_UP, &ObjectLijst::OnKlik, this);
  Bind(wxEVT_SIZE, &ObjectLijst::OnGrootte, this);
}

void ObjectLijst::Zet(const Route* route, std::vector<Rij> rijen, RechtsFn rechts) {
  m_route = route;
  m_rijen = std::move(rijen);
  m_rechts = std::move(rechts);
  m_hoogte.assign(m_rijen.size(), -1);
  SetRowCount(m_rijen.size());
  RefreshAll();
}

void ObjectLijst::WerkTekstenBij() { Refresh(); }

bool ObjectLijst::Geldig(const Rij& r) const {
  if (!m_route || r.index < 0) return false;
  return r.sector ? r.index < (int)m_route->marifoon.size()
                  : r.index < (int)m_route->objecten.size();
}

bool ObjectLijst::IsOpen(const Rij& r) const {
  return r.index >= 0 && !r.sector && m_open.count({false, r.index});
}

std::vector<ObjectLijst::Regel> ObjectLijst::Regels(const Rij& r, int breedte, wxDC& dc) const {
  std::vector<Regel> uit;
  if (!m_route || r.index < 0 || r.sector || r.index >= (int)m_route->objecten.size()) return uit;
  const Object& o = m_route->objecten[r.index];
  int x0 = FromDIP(36), ruimte = breedte - x0 - FromDIP(16);
  auto voeg = [&](const wxString& t, bool vet = false, int insp = 0,
                  wxColour k = wxColour(68, 68, 68)) {
    wxFont f = dc.GetFont();
    if (vet) {
      wxFont v = f;
      v.SetWeight(wxFONTWEIGHT_BOLD);
      dc.SetFont(v);
    }
    for (const auto& s : Afbreken(dc, t, ruimte - insp)) uit.push_back({s, "", insp, vet, k});
    dc.SetFont(f);
  };
  if (!o.melding.IsEmpty() && !o.Samenvatting().IsEmpty()) voeg(o.Samenvatting());
  for (const auto& kv : o.kaart)
    if (kv.first == "Bediening") voeg(kv.second, false, 0, TEKST);
  for (const auto& kv : o.kaart)
    if (kv.first == "Aanvragen") voeg("Aanvragen: " + kv.second);
  int kolom = FromDIP(70);
  for (wxString w : o.wanneer) {
    if (w.Contains("\t")) {
      wxString l = w.BeforeFirst('\t').Strip(wxString::both);
      wxString rt = w.AfterFirst('\t');
      if (dc.GetTextExtent(l).x + FromDIP(8) > kolom) {  // lang label: waarde op eigen regel
        voeg(l);
        for (const auto& s : Afbreken(dc, rt, ruimte - kolom))
          uit.push_back({"", s, 0, false, wxColour(68, 68, 68)});
      } else {
        wxArrayString d = Afbreken(dc, rt, ruimte - kolom);
        for (size_t i = 0; i < d.size(); i++)
          uit.push_back({i == 0 ? l : wxString(), d[i], 0, false, wxColour(68, 68, 68)});
      }
    } else {
      voeg(w.Strip(wxString::both), true, 0, TEKST);
    }
  }
  for (const auto& kv : o.kaart) {
    if (kv.first == "Bediening" || kv.first == "Aanvragen" || kv.first == "Marifoon") continue;
    if (!o.wanneer.IsEmpty() && kv.first.StartsWith("Bedieningstijden")) continue;
    voeg(kv.first + ": " + kv.second);
  }
  // scheepvaartberichten: per bericht wat, wanneer en de tekst
  std::set<wxString> getoond;
  for (const auto& n : o.nts) {
    wxColour k = n.ernst >= 2 ? ROOD_TEKST : n.ernst == 1 ? LETOP : wxColour(68, 68, 68);
    voeg(U("NtS ") + n.nummer + U(" · ") + n.tekst, true, 0, k);
    if (!getoond.insert(n.nummer).second) continue;  // zelfde bericht: tekst maar één keer
    wxString t = n.inhoud;
    if (t.length() > 420) t = t.Left(400).BeforeLast(' ') + U(" …");
    if (!t.IsEmpty()) voeg(t, false, FromDIP(8));
    wxString bron = n.bron;
    if (!n.telefoon.IsEmpty()) bron += (bron.IsEmpty() ? "" : U(" · ")) + n.telefoon;
    if (!bron.IsEmpty()) voeg(U("Bron: ") + bron, false, FromDIP(8), GRIJS);
  }
  return uit;
}

wxCoord ObjectLijst::OnGetRowHeight(size_t i) const {
  if (i >= m_rijen.size()) return FromDIP(30);
  if (i < m_hoogte.size() && m_hoogte[i] > 0) return m_hoogte[i];
  wxClientDC dc(const_cast<ObjectLijst*>(this));
  dc.SetFont(GetFont());
  const Rij& r = m_rijen[i];
  int ch = dc.GetCharHeight(), pad = FromDIP(8);
  int w = std::max(FromDIP(150), GetClientSize().GetWidth());
  int h = pad * 2 + ch + FromDIP(2);
  if (r.index >= 0 && !r.sector && !r.gepasseerd && Geldig(r)) {
    const Object& o = m_route->objecten[r.index];
    wxString sub = o.melding.IsEmpty() ? o.Samenvatting() : o.melding;
    int badge = o.vhf.IsEmpty() ? 0 : VhfBreedte(dc, o.vhf[0]) + FromDIP(8);
    if (!sub.IsEmpty() || badge)
      h += FromDIP(2) +
           (int)Afbreken(dc, sub, w - FromDIP(36) - FromDIP(16) - badge).size() * ch;
    if (IsOpen(r)) {
      auto regels = Regels(r, w, dc);
      if (!regels.empty()) h += FromDIP(6) + (int)regels.size() * (ch + FromDIP(1));
    }
  }
  if (i < m_hoogte.size()) m_hoogte[i] = h;
  return h;
}

void ObjectLijst::TekenRij(wxDC& dc, size_t i, const wxRect& rc) const {
  const Rij& r = m_rijen[i];
  bool gekozen = r.index >= 0 && m_gekozen == std::make_pair(r.sector, r.index);
  wxColour bg = gekozen ? GEKOZEN : r.actueel ? ACTUEEL : ACHTERGROND;
  dc.SetPen(*wxTRANSPARENT_PEN);
  dc.SetBrush(wxBrush(bg));
  dc.DrawRectangle(rc);
  dc.SetPen(wxPen(wxColour(237, 237, 237)));
  dc.DrawLine(rc.x, rc.GetBottom(), rc.GetRight() + 1, rc.GetBottom());

  int ch = dc.GetCharHeight(), pad = FromDIP(8), x0 = FromDIP(36), xr = rc.GetRight() - FromDIP(16);
  int y = rc.y + pad;
  std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::CreateFromUnknownDC(dc));
  wxFont basis = GetFont();
  wxFont vet = basis;
  vet.SetWeight(wxFONTWEIGHT_BOLD);
  wxFont groot = basis;
  groot.SetPointSize(basis.GetPointSize() + 1);
  wxFont groot_vet = groot;
  groot_vet.SetWeight(wxFONTWEIGHT_BOLD);

  if (r.index < 0) {  // tekstregel
    dc.SetFont(basis);
    dc.SetTextForeground(GRIJS);
    dc.DrawText(Inkorten(dc, r.tekst, xr - FromDIP(16)), FromDIP(16), y);
    return;
  }
  if (!Geldig(r)) return;  // rij van een route die er niet meer is
  if (r.sector) {
    const Sector& s = m_route->marifoon[r.index];
    if (gc) {
      gc->SetPen(wxPen(BLAUW, FromDIP(2)));
      double cy = y + ch / 2.0, a = FromDIP(16), b = FromDIP(28), hh = FromDIP(4);
      gc->StrokeLine(a, cy, b, cy);
      gc->StrokeLine(a, cy - hh, a, cy + hh);
      gc->StrokeLine(b, cy - hh, b, cy + hh);
    }
    dc.SetFont(basis);
    int bw = VhfBreedte(dc, s.kanaal);
    TekenVhf(dc, s.kanaal, xr - bw, y + ch / 2, false);
    dc.SetFont(groot);
    wxString rt = m_rechts ? m_rechts(r) : wxString();
    int rw = dc.GetTextExtent(rt).x;
    dc.SetTextForeground(BLAUW);
    dc.DrawText(rt, xr - bw - FromDIP(8) - rw, y);
    dc.DrawText(Inkorten(dc, s.naam, xr - bw - rw - x0 - FromDIP(16)), x0, y);
    return;
  }
  const Object& o = m_route->objecten[r.index];
  int cat = Categorie(o);
  wxColour stip = r.gepasseerd ? GEPASSEERD : KleurVan(cat);
  if (gc) {
    double d = FromDIP(10);
    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(stip));
    gc->DrawEllipse(FromDIP(16), y + (ch - d) / 2.0 + 1, d, d);
  }
  dc.SetFont(r.actueel ? groot_vet : groot);
  dc.SetTextForeground(r.gepasseerd ? LICHTGRIJS : TEKST);
  wxString rt = r.gepasseerd ? wxString() : (m_rechts ? m_rechts(r) : wxString());
  int rw = dc.GetTextExtent(rt).x;
  dc.DrawText(rt, xr - rw, y);
  int tag = 0;
  wxColour tagkleur;
  if (!r.gepasseerd && o.NtsErnst() >= 0) {
    int e = o.NtsErnst();
    tagkleur = e >= 2 ? ACTIE : e == 1 ? LETOP : wxColour(150, 150, 150);
    dc.SetFont(basis);
    tag = dc.GetTextExtent("NtS").x + FromDIP(10);
    dc.SetFont(r.actueel ? groot_vet : groot);
  }
  wxString naam = Inkorten(dc, o.naam, xr - rw - x0 - FromDIP(10) - (tag ? tag + FromDIP(6) : 0));
  dc.DrawText(naam, x0, y);
  if (tag && gc) {
    int nx = x0 + dc.GetTextExtent(naam).x + FromDIP(6);
    dc.SetFont(basis);
    int th = dc.GetCharHeight();
    gc->SetPen(wxPen(tagkleur, 1));
    gc->SetBrush(*wxTRANSPARENT_BRUSH);
    gc->DrawRoundedRectangle(nx, y + (ch - th) / 2.0, tag, th, FromDIP(3));
    dc.SetTextForeground(tagkleur);
    dc.DrawText("NtS", nx + FromDIP(5), y + (ch - th) / 2);
  }
  y += ch + FromDIP(4);
  if (r.gepasseerd) return;

  dc.SetFont(basis);
  wxString sub = o.melding.IsEmpty() ? o.Samenvatting() : o.melding;
  wxColour subkleur = o.melding.IsEmpty() ? GRIJS : (o.laag == 1 ? ROOD_TEKST : LETOP);
  int badge = 0;
  if (!o.vhf.IsEmpty()) {
    int bw = VhfBreedte(dc, o.vhf[0]);
    TekenVhf(dc, o.vhf[0], xr - bw, y + ch / 2, false);
    badge = bw + FromDIP(8);
  }
  dc.SetTextForeground(subkleur);
  for (const auto& s : Afbreken(dc, sub, xr - x0 - badge)) {
    dc.DrawText(s, x0, y);
    y += ch;
  }
  if (!IsOpen(r)) return;
  y += FromDIP(6);
  int kolom = FromDIP(70);
  for (const auto& g : Regels(r, rc.width, dc)) {
    dc.SetFont(g.vet ? vet : basis);
    dc.SetTextForeground(g.kleur.IsOk() ? g.kleur : GRIJS);
    if (!g.links.IsEmpty()) dc.DrawText(g.links, x0 + g.inspring, y);
    if (!g.rechts.IsEmpty()) dc.DrawText(g.rechts, x0 + kolom, y);
    y += ch + FromDIP(1);
  }
}

void ObjectLijst::OnPaint(wxPaintEvent&) {
  wxAutoBufferedPaintDC dc(this);
  dc.SetBackground(wxBrush(ACHTERGROND));
  dc.Clear();
  dc.SetFont(GetFont());
  int w = GetClientSize().GetWidth(), y = 0;
  for (size_t i = GetVisibleRowsBegin(); i < GetVisibleRowsEnd() && i < m_rijen.size(); i++) {
    int h = OnGetRowHeight(i);
    TekenRij(dc, i, wxRect(0, y, w, h));
    y += h;
  }
}

void ObjectLijst::OnKlik(wxMouseEvent& e) {
  int i = VirtualHitTest(e.GetPosition().y);
  if (i < 0 || i >= (int)m_rijen.size()) return;
  const Rij& r = m_rijen[i];
  if (r.index < 0) return;
  auto sleutel = std::make_pair(r.sector, r.index);
  if (!r.sector) {
    if (m_open.count(sleutel))
      m_open.erase(sleutel);
    else
      m_open.insert(sleutel);
    if (i < (int)m_hoogte.size()) m_hoogte[i] = -1;
  }
  m_gekozen = sleutel;
  RefreshAll();
  if (m_gekozen_fn) m_gekozen_fn(r);
}

void ObjectLijst::OnGrootte(wxSizeEvent& e) {
  e.Skip();
  std::fill(m_hoogte.begin(), m_hoogte.end(), -1);
  RefreshAll();
}

void ObjectLijst::Selecteer(bool sector, int index) {
  m_gekozen = {sector, index};
  for (size_t i = 0; i < m_rijen.size(); i++)
    if (m_rijen[i].sector == sector && m_rijen[i].index == index) {
      if (i < GetVisibleRowsBegin() || i + 1 >= GetVisibleRowsEnd())
        ScrollToRow(i >= 2 ? i - 2 : 0);
      break;
    }
  Refresh();
}

void ObjectLijst::ScrollNaarActueel() {
  for (size_t i = 0; i < m_rijen.size(); i++)
    if (m_rijen[i].actueel) {
      ScrollToRow(i >= 2 ? i - 2 : 0);
      return;
    }
}

// ---------------------------------------------------------------------------
// Tekst

Tekst::Tekst(wxWindow* ouder, const wxColour& kleur) : wxStaticText(ouder, wxID_ANY, "") {
  SetForegroundColour(kleur);
  SetMinSize(wxSize(FromDIP(40), -1));
  Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
    e.Skip();
    if (e.GetSize().GetWidth() != m_breedte) CallAfter([this] { Breek(); });
  });
}

void Tekst::Zet(const wxString& t) {
  m_tekst = t;
  m_breedte = -1;
  Breek();
}

void Tekst::Breek() {
  int w = GetSize().GetWidth();
  if (w <= FromDIP(20)) w = GetParent() ? GetParent()->GetClientSize().GetWidth() - FromDIP(24) : 300;
  if (w == m_breedte && GetLabel() != "") return;
  m_breedte = w;
  SetLabel(m_tekst);
  Wrap(std::max(FromDIP(40), w));
  int h = 0;
  if (!m_tekst.IsEmpty()) {  // echte hoogte van de afgebroken tekst (ook bij kleinere letter)
    wxClientDC dc(this);
    dc.SetFont(GetFont());
    wxCoord bw = 0, bh = 0;
    dc.GetMultiLineTextExtent(GetLabel(), &bw, &bh);
    h = std::max<int>(bh, ((int)GetLabel().Freq('\n') + 1) * GetCharHeight());
  }
  if (GetMinSize().GetHeight() != h) {
    SetMinSize(wxSize(FromDIP(40), h));
    if (GetParent()) GetParent()->Layout();
  }
  Show(!m_tekst.IsEmpty());
}

}  // namespace ui
