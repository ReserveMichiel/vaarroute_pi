// Vaarroute plugin: opgeslagen reizen.
// License: GPLv3+
#include "reizen.h"

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/jsonreader.h>
#include <wx/jsonwriter.h>

#define U(s) wxString::FromUTF8(s)

namespace {
wxJSONValue Naar(const ReisPunt& p) {
  wxJSONValue v;
  v["gezet"] = p.gezet;
  v["gps"] = p.gps;
  v["lat"] = p.lat;
  v["lon"] = p.lon;
  v["naam"] = p.naam;
  return v;
}
ReisPunt Van(wxJSONValue v) {
  ReisPunt p;
  p.gezet = v["gezet"].IsBool() && v["gezet"].AsBool();
  p.gps = v["gps"].IsBool() && v["gps"].AsBool();
  p.lat = v["lat"].IsDouble() || v["lat"].IsInt() ? v["lat"].AsDouble() : 0;
  p.lon = v["lon"].IsDouble() || v["lon"].IsInt() ? v["lon"].AsDouble() : 0;
  p.naam = v["naam"].IsString() ? v["naam"].AsString() : wxString();
  return p;
}
wxJSONValue Lijst(const wxArrayString& a) {
  wxJSONValue v;
  v.SetType(wxJSONTYPE_ARRAY);
  for (const auto& s : a) v.Append(s);
  return v;
}
wxArrayString Lijst(wxJSONValue v) {
  wxArrayString a;
  for (int i = 0; i < v.Size(); i++)
    if (v[i].IsString()) a.Add(v[i].AsString());
  return a;
}
}  // namespace

bool Reizen::Laad() {
  m_reizen.clear();
  if (!wxFileExists(m_bestand)) return true;
  wxFFile f(m_bestand, "rb");
  wxString tekst;
  if (!f.IsOpened() || !f.ReadAll(&tekst, wxConvUTF8)) return false;
  wxJSONReader lezer;
  wxJSONValue j;
  if (lezer.Parse(tekst, &j) > 0) return false;
  wxJSONValue l = j["reizen"];
  for (int i = 0; i < l.Size(); i++) {
    wxJSONValue x = l[i];
    OpgeslagenReis r;
    r.naam = x["naam"].AsString();
    r.van = Van(x["van"]);
    r.naar = Van(x["naar"]);
    for (int k = 0; k < x["via"].Size(); k++) r.via.push_back(Van(x["via"][k]));
    r.via_vaarweg = Lijst(x["via_vaarweg"]);
    r.route_vaarwegen = Lijst(x["route"]);
    if (!r.naam.IsEmpty()) m_reizen.push_back(r);
  }
  return true;
}

bool Reizen::Bewaar() const {
  wxJSONValue j, l;
  l.SetType(wxJSONTYPE_ARRAY);
  for (const auto& r : m_reizen) {
    wxJSONValue x;
    x["naam"] = r.naam;
    x["van"] = Naar(r.van);
    x["naar"] = Naar(r.naar);
    wxJSONValue via;
    via.SetType(wxJSONTYPE_ARRAY);
    for (const auto& p : r.via) via.Append(Naar(p));
    x["via"] = via;
    x["via_vaarweg"] = Lijst(r.via_vaarweg);
    x["route"] = Lijst(r.route_vaarwegen);
    l.Append(x);
  }
  j["reizen"] = l;
  wxString tekst;
  wxJSONWriter(wxJSONWRITER_STYLED).Write(j, tekst);
  wxFileName::Mkdir(wxFileName(m_bestand).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  wxString tijdelijk = m_bestand + ".nieuw";
  {
    wxFFile f(tijdelijk, "wb");
    if (!f.IsOpened() || !f.Write(tekst, wxConvUTF8)) return false;
  }
  return wxRenameFile(tijdelijk, m_bestand, true);
}

void Reizen::Zet(const OpgeslagenReis& r) {
  for (auto& x : m_reizen)
    if (x.naam == r.naam) {
      x = r;
      return;
    }
  m_reizen.push_back(r);
}

void Reizen::Verwijder(size_t i) {
  if (i < m_reizen.size()) m_reizen.erase(m_reizen.begin() + i);
}

void Reizen::Hernoem(size_t i, const wxString& naam) {
  if (i < m_reizen.size() && !naam.IsEmpty()) m_reizen[i].naam = naam;
}

void BeheerReizen(wxWindow* ouder, Reizen* reizen) {
  wxDialog dlg(ouder, wxID_ANY, "Opgeslagen reizen", wxDefaultPosition, wxSize(420, 380),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
  auto* hoofd = new wxBoxSizer(wxVERTICAL);
  auto* lijst = new wxListBox(&dlg, wxID_ANY);
  hoofd->Add(lijst, 1, wxEXPAND | wxALL, 10);
  auto* knoppen = new wxBoxSizer(wxHORIZONTAL);
  auto* hernoem = new wxButton(&dlg, wxID_ANY, "Hernoem");
  auto* weg = new wxButton(&dlg, wxID_ANY, "Verwijder");
  knoppen->Add(hernoem, 0, wxRIGHT, 6);
  knoppen->Add(weg, 0);
  knoppen->AddStretchSpacer();
  knoppen->Add(new wxButton(&dlg, wxID_CANCEL, "Sluit"), 0);
  hoofd->Add(knoppen, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
  dlg.SetSizer(hoofd);
  auto vul = [&]() {
    lijst->Clear();
    for (const auto& r : reizen->Alle()) lijst->Append(r.naam);
  };
  hernoem->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
    int i = lijst->GetSelection();
    if (i < 0) return;
    wxString n = wxGetTextFromUser("Nieuwe naam", "Reis hernoemen", reizen->Alle()[i].naam, &dlg);
    n = n.Strip(wxString::both);
    if (n.IsEmpty()) return;
    reizen->Hernoem(i, n);
    reizen->Bewaar();
    vul();
  });
  weg->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
    int i = lijst->GetSelection();
    if (i < 0) return;
    if (wxMessageBox(U("Reis ‘") + reizen->Alle()[i].naam + U("’ verwijderen?"), "Vaarroute",
                     wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, &dlg) != wxYES)
      return;
    reizen->Verwijder(i);
    reizen->Bewaar();
    vul();
  });
  vul();
  dlg.ShowModal();
}
