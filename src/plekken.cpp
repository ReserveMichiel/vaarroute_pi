// Vaarroute plugin: eigen plekken.
// License: GPLv3+
#include "plekken.h"

#include <algorithm>

#include <wx/display.h>
#include <wx/fileconf.h>

#include "lvbhb.h"
#include "ocpn_plugin.h"

#include <algorithm>

#include <wx/ffile.h>
#include <wx/listctrl.h>
#include <wx/filename.h>

#include <wx/jsonreader.h>
#include <wx/jsonwriter.h>

namespace {
wxString U(const char* s) { return wxString::FromUTF8(s); }

wxString Getal(double v, int d) {
  wxString t = wxString::FromCDouble(v, d);
  t.Replace(".", ",");
  return t;
}
}  // namespace

wxString Plek::Groep() const {
  wxString g = naam.BeforeFirst('(').Strip(wxString::both);
  return g.IsEmpty() ? naam : g;
}

const wxArrayString& Plekken::Soorten() {
  static wxArrayString s;
  if (s.IsEmpty())
    for (const char* x : {"ligplaats", "passantenhaven", "droogvalplek", "ankerplek", "anders"})
      s.Add(x);
  return s;
}

wxColour Plekken::Kleur(const wxString& soort) {
  if (soort == "ligplaats") return wxColour(24, 95, 165);
  if (soort == "passantenhaven") return wxColour(59, 140, 60);
  if (soort == "droogvalplek") return wxColour(196, 150, 60);
  if (soort == "ankerplek") return wxColour(40, 60, 110);
  return wxColour(120, 120, 120);
}

wxString Plekken::Letter(const wxString& soort) {
  if (soort == "ligplaats") return "L";
  if (soort == "passantenhaven") return "P";
  if (soort == "droogvalplek") return "D";
  if (soort == "ankerplek") return "A";
  return "";
}

bool Plekken::Laad() {
  m_plekken.clear();
  if (!wxFileExists(m_bestand)) return true;
  wxFFile f(m_bestand, "rb");
  wxString tekst;
  if (!f.IsOpened() || !f.ReadAll(&tekst, wxConvUTF8)) return false;
  wxJSONReader lezer;
  wxJSONValue j;
  if (lezer.Parse(tekst, &j) > 0) return false;
  if (j["opkaart"].IsBool()) m_op_kaart = j["opkaart"].AsBool();
  wxJSONValue lijst = j["plekken"];
  for (int i = 0; i < lijst.Size(); i++) {
    wxJSONValue x = lijst[i];
    Plek p;
    p.naam = x["naam"].AsString();
    p.soort = x["soort"].IsString() ? x["soort"].AsString() : wxString("anders");
    p.notitie = x["notitie"].IsString() ? x["notitie"].AsString() : wxString();
    p.telefoon = x["telefoon"].IsString() ? x["telefoon"].AsString() : wxString();
    p.gebruikt = x["gebruikt"].IsString() ? x["gebruikt"].AsString() : wxString();
    p.lat = x["lat"].AsDouble();
    p.lon = x["lon"].AsDouble();
    if (!p.naam.IsEmpty()) m_plekken.push_back(p);
  }
  return true;
}

bool Plekken::Bewaar() const {
  wxJSONValue j;
  j["opkaart"] = m_op_kaart;
  wxJSONValue lijst;
  lijst.SetType(wxJSONTYPE_ARRAY);
  for (const auto& p : m_plekken) {
    wxJSONValue x;
    x["naam"] = p.naam;
    x["soort"] = p.soort;
    x["notitie"] = p.notitie;
    x["telefoon"] = p.telefoon;
    x["gebruikt"] = p.gebruikt;
    x["lat"] = p.lat;
    x["lon"] = p.lon;
    lijst.Append(x);
  }
  j["plekken"] = lijst;
  wxString tekst;
  wxJSONWriter schrijver(wxJSONWRITER_STYLED);
  schrijver.Write(j, tekst);
  wxFileName::Mkdir(wxFileName(m_bestand).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  wxString tijdelijk = m_bestand + ".nieuw";
  {
    wxFFile f(tijdelijk, "wb");
    if (!f.IsOpened() || !f.Write(tekst, wxConvUTF8)) return false;
  }
  return wxRenameFile(tijdelijk, m_bestand, true);
}

int Plekken::Voeg(const Plek& p) {
  m_plekken.push_back(p);
  return (int)m_plekken.size() - 1;
}

void Plekken::Verwijder(size_t i) {
  if (i < m_plekken.size()) m_plekken.erase(m_plekken.begin() + i);
}

void Plekken::Gebruikt(size_t i) {
  if (i < m_plekken.size()) m_plekken[i].gebruikt = wxDateTime::Now().FormatISOCombined();
}

std::vector<int> Plekken::Zoek(const wxString& tekst) const {
  std::vector<int> uit;
  wxArrayString woorden = wxSplit(tekst.Lower().Strip(wxString::both), ' ');
  for (int i = 0; i < (int)m_plekken.size(); i++) {
    const Plek& p = m_plekken[i];
    wxString alles = (p.naam + " " + p.soort + " " + p.notitie).Lower();
    bool past = true;
    for (const auto& w : woorden)
      if (!w.IsEmpty() && !alles.Contains(w)) past = false;
    if (past) uit.push_back(i);
  }
  bool leeg = tekst.Strip(wxString::both).IsEmpty();
  std::sort(uit.begin(), uit.end(), [&](int a, int b) {
    const Plek &x = m_plekken[a], &y = m_plekken[b];
    if (leeg && x.gebruikt != y.gebruikt) return x.gebruikt > y.gebruikt;
    return x.naam.CmpNoCase(y.naam) < 0;
  });
  return uit;
}

// ---------------------------------------------------------------------------

bool BewerkPlek(wxWindow* ouder, Plek* p, bool nieuw) {
  wxDialog dlg(ouder, wxID_ANY, nieuw ? U("Bewaar als plaats") : U("Plaats wijzigen"));
  auto* g = new wxFlexGridSizer(2, 6, 10);
  g->AddGrowableCol(1);
  auto label = [&](const wxString& t) {
    g->Add(new wxStaticText(&dlg, wxID_ANY, t), 0, wxALIGN_CENTER_VERTICAL);
  };
  label("Naam");
  auto* naam = new wxTextCtrl(&dlg, wxID_ANY, p->naam, wxDefaultPosition, wxSize(320, -1));
  naam->SetHint("bijv. Leiden (historische haven)");
  g->Add(naam, 1, wxEXPAND);
  label("Soort");
  auto* soort = new wxChoice(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize, Plekken::Soorten());
  int s = Plekken::Soorten().Index(p->soort);
  soort->SetSelection(s == wxNOT_FOUND ? (int)Plekken::Soorten().size() - 1 : s);
  g->Add(soort, 0);
  label("Notitie");
  auto* notitie = new wxTextCtrl(&dlg, wxID_ANY, p->notitie, wxDefaultPosition,
                                 wxSize(320, 70), wxTE_MULTILINE);
  notitie->SetHint("bijv. bellen havenmeester; schepencarrousel mag");
  g->Add(notitie, 1, wxEXPAND);
  label("Telefoon");
  auto* tel = new wxTextCtrl(&dlg, wxID_ANY, p->telefoon);
  g->Add(tel, 1, wxEXPAND);
  label("Positie");
  g->Add(new wxStaticText(&dlg, wxID_ANY,
                          wxString::Format(U("%.5f° N  %.5f° O"), p->lat, p->lon)),
         0, wxALIGN_CENTER_VERTICAL);

  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  hoofd->Add(g, 1, wxEXPAND | wxALL, 12);
  auto* uitleg = new wxStaticText(
      &dlg, wxID_ANY, U("Tip: wat vóór de haakjes staat (\"Leiden\") groepeert plaatsen in de lijst."));
  uitleg->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  hoofd->Add(uitleg, 0, wxLEFT | wxRIGHT, 12);
  hoofd->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL, 12);
  dlg.SetSizerAndFit(hoofd);
  naam->SetFocus();
  while (dlg.ShowModal() == wxID_OK) {
    wxString n = naam->GetValue().Strip(wxString::both);
    if (n.IsEmpty()) {
      wxMessageBox("Geef de plaats een naam.", "Vaarroute", wxOK | wxICON_INFORMATION, &dlg);
      continue;
    }
    p->naam = n;
    p->soort = Plekken::Soorten()[soort->GetSelection()];
    p->notitie = notitie->GetValue().Strip(wxString::both);
    p->telefoon = tel->GetValue().Strip(wxString::both);
    return true;
  }
  return false;
}

int PlekkenVenster(wxWindow* ouder, Plekken* plekken, bool kiezen, const wxString& titel,
                   std::function<void()> gewijzigd, std::function<void(const Plek&)> toon,
                   Lvbhb* lvbhb, double diepgang, Plek* lvbhb_keuze) {
  wxDialog dlg(ouder, wxID_ANY, titel, wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
  // plaats: links naast het paneel, bovenkant gelijk; daarna zoals de schipper het liet
  wxFileConfig* conf = GetOCPNConfigObject();
  wxRect vak(-1, -1, dlg.FromDIP(560), dlg.FromDIP(640));
  if (ouder) {
    wxRect p = ouder->GetScreenRect();
    vak.height = std::max(dlg.FromDIP(420), std::min(p.height - dlg.FromDIP(40), dlg.FromDIP(760)));
    vak.x = p.x - vak.width - dlg.FromDIP(8);
    vak.y = p.y + dlg.FromDIP(8);
  }
  bool lv_bron = false;
  if (conf) {
    conf->SetPath("/PlugIns/Vaarroute/PlaatsenVenster");
    conf->Read("X", &vak.x, vak.x);
    conf->Read("Y", &vak.y, vak.y);
    conf->Read("B", &vak.width, vak.width);
    conf->Read("H", &vak.height, vak.height);
    conf->Read("Lvbhb", &lv_bron, false);
  }
  if (!lvbhb || lvbhb->Alle().empty()) lv_bron = false;
  // nooit buiten beeld
  int scherm = wxDisplay::GetFromPoint(wxPoint(vak.x + vak.width / 2, vak.y + 10));
  wxRect s = wxDisplay(scherm == wxNOT_FOUND ? 0 : scherm).GetClientArea();
  vak.width = std::min(vak.width, s.width);
  vak.height = std::min(vak.height, s.height);
  vak.x = std::max(s.x, std::min(vak.x, s.GetRight() - vak.width));
  vak.y = std::max(s.y, std::min(vak.y, s.GetBottom() - vak.height));
  dlg.SetSize(vak);
  auto onthoud = [&dlg, conf, &lv_bron] {
    if (!conf) return;
    wxRect r = dlg.GetScreenRect();
    conf->SetPath("/PlugIns/Vaarroute/PlaatsenVenster");
    conf->Write("X", r.x);
    conf->Write("Y", r.y);
    conf->Write("B", r.width);
    conf->Write("H", r.height);
    conf->Write("Lvbhb", lv_bron);
  };

  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  // bron: eigen plaatsen of de LVBHB-ligplekken
  wxRadioButton *eigen_r = nullptr, *lv_r = nullptr;
  if (lvbhb && !lvbhb->Alle().empty()) {
    auto* bron = new wxBoxSizer(wxHORIZONTAL);
    eigen_r = new wxRadioButton(&dlg, wxID_ANY, wxString::Format("Mijn plaatsen (%zu)", plekken->size()),
                                wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
    lv_r = new wxRadioButton(&dlg, wxID_ANY,
                             wxString::Format("LVBHB-ligplekken (%zu)", lvbhb->Alle().size()));
    eigen_r->SetValue(!lv_bron);
    lv_r->SetValue(lv_bron);
    bron->Add(eigen_r, 0, wxRIGHT, 16);
    bron->Add(lv_r, 0);
    hoofd->Add(bron, 0, wxLEFT | wxRIGHT | wxTOP, 10);
  }
  auto* zoek = new wxTextCtrl(&dlg, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                              wxTE_PROCESS_ENTER);
  zoek->SetHint("zoek op naam, soort of notitie, bijv. leiden of anker");
  hoofd->Add(zoek, 0, wxEXPAND | wxALL, 10);
  auto* lijst = new wxListCtrl(&dlg, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                               wxLC_REPORT | wxLC_SINGLE_SEL);
  lijst->AppendColumn("Naam", wxLIST_FORMAT_LEFT, dlg.FromDIP(220));
  lijst->AppendColumn("Soort", wxLIST_FORMAT_LEFT, dlg.FromDIP(120));
  lijst->AppendColumn("Notitie", wxLIST_FORMAT_LEFT, dlg.FromDIP(240));
  hoofd->Add(lijst, 3, wxEXPAND | wxLEFT | wxRIGHT, 10);
  // wat er van de gekozen plek bekend is
  auto* info = new wxTextCtrl(&dlg, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                              wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH2 | wxBORDER_THEME);
  hoofd->Add(info, 2, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);
  auto* leeg = new wxStaticText(&dlg, wxID_ANY,
                                U("Nog geen plaatsen. Bewaar een plaats met rechts klikken op de "
                                  "kaart → ‘Vaarroute: bewaar als plaats…’."));
  leeg->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT));
  hoofd->Add(leeg, 0, wxEXPAND | wxALL, 10);
  auto* opkaart = new wxCheckBox(&dlg, wxID_ANY, "Op de kaart tonen");
  hoofd->Add(opkaart, 0, wxLEFT | wxRIGHT | wxTOP, 10);

  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  auto* wijzig = new wxButton(&dlg, wxID_ANY, "Wijzig");
  auto* weg = new wxButton(&dlg, wxID_ANY, "Verwijder");
  auto* kaart = new wxButton(&dlg, wxID_ANY, "Toon op kaart");
  knoppen->Add(wijzig, 0, wxRIGHT, 6);
  knoppen->Add(weg, 0, wxRIGHT, 6);
  knoppen->Add(kaart, 0, wxRIGHT, 6);
  knoppen->AddStretchSpacer();
  if (kiezen) knoppen->Add(new wxButton(&dlg, wxID_OK, "Kies"), 0, wxRIGHT, 6);
  knoppen->Add(new wxButton(&dlg, wxID_CANCEL, kiezen ? "Annuleer" : "Sluit"), 0);
  hoofd->Add(knoppen, 0, wxEXPAND | wxALL, 10);
  dlg.SetSizer(hoofd);

  // de LVBHB-ligplekken als plekken (alleen om te tonen en te kiezen)
  std::vector<Plek> lv;
  std::vector<long> lv_id;
  if (lvbhb)
    for (const auto& l : lvbhb->Alle()) {
      Plek p;
      p.naam = l.naam;
      p.soort = lvbhb->CategorieNaam(l.cat);
      p.notitie = l.beschrijving;
      p.lat = l.lat;
      p.lon = l.lon;
      wxString waar = l.plaats.IsEmpty() ? l.vaarwater : l.plaats;
      if (!waar.IsEmpty() && !p.naam.Lower().Contains(waar.Lower())) p.telefoon = waar;  // alleen voor zoeken
      lv.push_back(p);
      lv_id.push_back(l.id);
    }

  std::vector<int> getoond;
  auto vul = [&]() {
    lijst->DeleteAllItems();
    getoond.clear();
    if (lv_bron) {
      wxString z = zoek->GetValue().Lower().Strip(wxString::both);
      std::vector<std::pair<wxString, int>> rij;
      for (size_t i = 0; i < lv.size(); i++) {
        const Plek& p = lv[i];
        if (!z.IsEmpty() && !p.naam.Lower().Contains(z) && !p.soort.Lower().Contains(z) &&
            !p.notitie.Lower().Contains(z) && !p.telefoon.Lower().Contains(z))
          continue;
        rij.emplace_back(p.naam.Lower(), (int)i);
      }
      std::sort(rij.begin(), rij.end());
      for (const auto& r : rij) getoond.push_back(r.second);
    } else {
      getoond = plekken->Zoek(zoek->GetValue());
    }
    const std::vector<Plek>& bron = lv_bron ? lv : plekken->Alle();
    for (size_t r = 0; r < getoond.size(); r++) {
      const Plek& p = bron[getoond[r]];
      long id = lijst->InsertItem((long)r, p.naam);
      lijst->SetItem(id, 1, p.soort);
      wxString n = p.notitie;
      n.Replace("\n", " ");
      lijst->SetItem(id, 2, n);
    }
    if (!getoond.empty()) lijst->SetItemState(0, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
    leeg->Show(!lv_bron && plekken->size() == 0);
    wijzig->SetLabel(lv_bron ? U("Bewaar als plaats…") : wxString("Wijzig"));
    weg->Show(!lv_bron);
    opkaart->SetLabel(lv_bron ? U("LVBHB-ligplekken op de kaart tonen")
                              : wxString("Plaatsen op de kaart tonen"));
    opkaart->SetValue(lv_bron ? lvbhb->OpKaart() : plekken->OpKaart());
    dlg.Layout();
  };
  auto gekozen = [&]() -> int {
    long r = lijst->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    return r >= 0 && r < (long)getoond.size() ? getoond[r] : -1;
  };
  auto toon_info = [&]() {
    int i = gekozen();
    info->Clear();
    if (i < 0) return;
    if (!lv_bron) {
      const Plek& p = plekken->Alle()[i];
      wxString t = p.soort;
      if (!p.telefoon.IsEmpty()) t += U(" · tel. ") + p.telefoon;
      if (!p.notitie.IsEmpty()) t += "\n\n" + p.notitie;
      info->SetValue(t);
      return;
    }
    const Ligplek* l = lvbhb->Plek(lv_id[i]);
    if (!l) return;
    wxString t = lvbhb->CategorieNaam(l->cat);
    if (!l->plaats.IsEmpty()) t += U(" · ") + l->plaats;
    if (!l->vaarwater.IsEmpty()) t += U(" · ") + l->vaarwater;
    t += "\n";
    wxString d;
    bool te_ondiep = false;
    if (l->diepgang_cm > 0) {
      d = wxString::Format("%.2f m", l->diepgang_cm / 100.0);
      d.Replace(".", ",");
      te_ondiep = diepgang > 0 && l->diepgang_cm / 100.0 < diepgang;
      d = U("Maximale diepgang ") + d + (te_ondiep ? U(" · te ondiep voor je schip") : wxString());
    } else {
      d = U("Maximale diepgang onbekend");
    }
    info->AppendText(t);
    if (te_ondiep) info->SetDefaultStyle(wxTextAttr(wxColour(179, 38, 30)));
    info->AppendText(d + "\n");
    info->SetDefaultStyle(wxTextAttr(wxNullColour));
    if (!l->beschrijving.IsEmpty()) info->AppendText("\n" + l->beschrijving + "\n");
    lvbhb->VraagDetails(l->id, true);
    const LigplekDetails* det = lvbhb->Details(l->id);
    if (det) {
      info->AppendText("\n");
      for (const auto& k : det->kenmerken) info->AppendText(k.first + ": " + k.second + "\n");
      for (const auto& w : det->websites) info->AppendText(w.second + "\n");
    } else if (lvbhb->DetailsBezig(l->id)) {
      info->AppendText(U("\nDetails ophalen…"));
    }
    info->ShowPosition(0);
  };
  auto bewaar = [&]() {
    plekken->Bewaar();
    if (gewijzigd) gewijzigd();
  };
  // details komen op de achtergrond binnen: het tekstvak bijwerken
  wxTimer klok(&dlg);
  long laatst_bezig = -1;
  dlg.Bind(wxEVT_TIMER, [&](wxTimerEvent&) {
    int i = gekozen();
    if (!lv_bron || i < 0) return;
    long id = lv_id[i];
    bool bezig = lvbhb->DetailsBezig(id);
    if (laatst_bezig == id && !bezig) {
      toon_info();
      laatst_bezig = -1;
    } else if (bezig) {
      laatst_bezig = id;
    }
  });
  klok.Start(1000);

  if (eigen_r) {
    eigen_r->Bind(wxEVT_RADIOBUTTON, [&](wxCommandEvent&) {
      lv_bron = false;
      vul();
      toon_info();
    });
    lv_r->Bind(wxEVT_RADIOBUTTON, [&](wxCommandEvent&) {
      lv_bron = true;
      vul();
      toon_info();
    });
  }
  zoek->Bind(wxEVT_TEXT, [&](wxCommandEvent&) {
    vul();
    toon_info();
  });
  zoek->Bind(wxEVT_TEXT_ENTER, [&](wxCommandEvent&) {
    if (kiezen && gekozen() >= 0) dlg.EndModal(wxID_OK);
  });
  lijst->Bind(wxEVT_LIST_ITEM_SELECTED, [&](wxListEvent&) { toon_info(); });
  lijst->Bind(wxEVT_LIST_ITEM_ACTIVATED, [&](wxListEvent&) {
    if (kiezen)
      dlg.EndModal(wxID_OK);
    else {
      wxCommandEvent e(wxEVT_BUTTON, wijzig->GetId());
      wijzig->GetEventHandler()->ProcessEvent(e);
    }
  });
  wijzig->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
    int i = gekozen();
    if (i < 0) return;
    if (lv_bron) {  // overnemen in de eigen plaatsen
      Plek p = lv[i];
      p.soort = "ligplaats";
      p.telefoon.clear();
      p.notitie = p.notitie.Left(400);
      if (!BewerkPlek(&dlg, &p, true)) return;
      plekken->Voeg(p);
      bewaar();
      if (eigen_r) eigen_r->SetLabel(wxString::Format("Mijn plaatsen (%zu)", plekken->size()));
      return;
    }
    Plek p = plekken->Alle()[i];
    if (!BewerkPlek(&dlg, &p, false)) return;
    (*plekken)[i] = p;
    bewaar();
    vul();
  });
  weg->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
    int i = gekozen();
    if (i < 0 || lv_bron) return;
    if (wxMessageBox(U("Plaats ‘") + plekken->Alle()[i].naam + U("’ verwijderen?"), "Vaarroute",
                     wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, &dlg) != wxYES)
      return;
    plekken->Verwijder(i);
    bewaar();
    vul();
  });
  kaart->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
    int i = gekozen();
    if (i >= 0 && toon) toon(lv_bron ? lv[i] : plekken->Alle()[i]);
  });
  opkaart->Bind(wxEVT_CHECKBOX, [&](wxCommandEvent&) {
    if (lv_bron) {
      lvbhb->ZetOpKaart(opkaart->GetValue());
      if (gewijzigd) gewijzigd();
    } else {
      plekken->ZetOpKaart(opkaart->GetValue());
      bewaar();
    }
  });
  vul();
  toon_info();
  zoek->SetFocus();
  int uit = -1;
  if (dlg.ShowModal() == wxID_OK) {
    int i = gekozen();
    if (i >= 0 && lv_bron) {
      if (lvbhb_keuze) *lvbhb_keuze = lv[i];
      if (lvbhb_keuze) lvbhb_keuze->telefoon.clear();
      uit = -2;
    } else {
      uit = i;
    }
  }
  klok.Stop();
  onthoud();
  return uit;
}
