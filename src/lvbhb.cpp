// Vaarroute plugin: ligplekken onderweg van de LVBHB.
// License: GPLv3+
#include "lvbhb.h"

#include <algorithm>

#include <wx/ffile.h>
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/image.h>
#include <wx/jsonreader.h>
#include <wx/jsonval.h>
#include <wx/jsonwriter.h>

#include "gegevens.h"
#include "ocpn_plugin.h"

#define U(s) wxString::FromUTF8(s)

const char* Lvbhb::SITE = "https://ligplekkenonderweg.lvbhb.nl";

namespace {

const int PAUZE_MS = 800;  // tussen twee opvragingen: de site niet belasten

wxString Tekst(const wxJSONValue& v) {
  if (v.IsString()) return v.AsString();
  return wxString();
}
double Getal(const wxJSONValue& v) {
  if (v.IsDouble()) return v.AsDouble();
  if (v.IsInt()) return v.AsInt();
  if (v.IsLong()) return (double)v.AsLong();
  if (v.IsUInt()) return v.AsUInt();
  return 0;
}

/// HTML uit de beschrijvingen omzetten in gewone tekst.
wxString ZonderHtml(wxString h) {
  h.Replace("\r", "");
  wxString klein = h.Lower();
  if (klein.Contains("<p") || klein.Contains("<br") || klein.Contains("<div")) {
    // echte HTML: regeleinden in de bron tellen niet mee
    h.Replace("\n", " ");
    for (const char* t : {"</p>", "</P>", "</div>", "</li>"}) h.Replace(t, "\n\n");
    for (const char* t : {"<br>", "<br/>", "<br />", "<BR>", "<BR />"}) h.Replace(t, "\n");
  }
  wxString uit;
  bool in_tag = false;
  for (wxUniChar c : h) {
    if (c == '<') in_tag = true;
    else if (c == '>') in_tag = false;
    else if (!in_tag) uit += c;
  }
  static const std::pair<const char*, const char*> E[] = {
      {"&nbsp;", " "},  {"&amp;", "&"},   {"&lt;", "<"},   {"&gt;", ">"},    {"&quot;", "\""},
      {"&#39;", "'"},   {"&apos;", "'"},  {"&euml;", "ë"}, {"&eacute;", "é"}, {"&egrave;", "è"},
      {"&iuml;", "ï"},  {"&ouml;", "ö"},  {"&uuml;", "ü"}, {"&auml;", "ä"},  {"&euro;", "€"},
      {"&ndash;", "–"}, {"&mdash;", "—"}, {"&rsquo;", "’"}, {"&lsquo;", "‘"}, {"&rdquo;", "”"},
      {"&ldquo;", "“"}, {"&hellip;", "…"}, {"&deg;", "°"}};
  for (const auto& e : E) uit.Replace(e.first, U(e.second));
  // numerieke codes: &#233;
  for (size_t p = uit.find("&#"); p != wxString::npos; p = uit.find("&#", p + 1)) {
    size_t q = uit.find(';', p);
    if (q == wxString::npos || q - p > 8) continue;
    long n;
    if (uit.Mid(p + 2, q - p - 2).ToLong(&n) && n > 0) uit = uit.Left(p) + wxUniChar((unsigned)n) + uit.Mid(q + 1);
  }
  // witregels opschonen
  wxString schoon;
  int leeg = 0;
  for (wxString r : wxSplit(uit, '\n', '\0')) {
    r.Trim(true).Trim(false);
    while (r.Replace("  ", " ")) {
    }
    if (r.IsEmpty()) {
      if (++leeg > 1 || schoon.IsEmpty()) continue;
    } else {
      leeg = 0;
    }
    schoon += r + "\n";
  }
  return schoon.Trim(true);
}

wxString Onbekend(const wxString& s) { return s == "Onbekend" ? wxString() : s; }

}  // namespace

Lvbhb::Lvbhb(const wxString& map) : m_map(map) {
  wxFileName::Mkdir(m_map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  wxFileName::Mkdir(Pad("iconen"), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  Connect(wxEVT_DOWNLOAD_EVENT, (wxObjectEventFunction)(wxEventFunction)&Lvbhb::OnDownload);
  m_pauze.SetOwner(this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Volgende(); }, m_pauze.GetId());
  if (wxFileConfig* c = GetOCPNConfigObject()) {
    c->SetPath("/PlugIns/Vaarroute");
    c->Read("LvbhbOpKaart", &m_op_kaart, true);
  }
}

Lvbhb::~Lvbhb() {
  Stop();
  Disconnect(wxEVT_DOWNLOAD_EVENT, (wxObjectEventFunction)(wxEventFunction)&Lvbhb::OnDownload);
}

void Lvbhb::Stop() {
  m_pauze.Stop();
  if (m_downloadt) OCPN_cancelDownloadFileBackground(m_handle);
  m_downloadt = false;
  m_wachtrij.clear();
  m_bezig.clear();
}

wxString Lvbhb::Pad(const wxString& naam) const {
  return m_map + wxFileName::GetPathSeparator() + naam;
}

void Lvbhb::ZetOpKaart(bool aan) {
  m_op_kaart = aan;
  if (wxFileConfig* c = GetOCPNConfigObject()) {
    c->SetPath("/PlugIns/Vaarroute");
    c->Write("LvbhbOpKaart", aan);
  }
}

// ---------------------------------------------------------------------------
// Lezen

void Lvbhb::Laad() {
  LeesCategorieen();
  LeesLijst();
  LeesDetails();
}

void Lvbhb::LeesCategorieen() {
  wxJSONValue j;
  if (!SchoonJson(Pad("categorieen.json")) || !LeesJson(Pad("categorieen.json"), &j)) return;
  m_categorieen.clear();
  for (int i = 0; i < j.Size(); i++) {
    LvbhbCategorie c;
    c.id = (int)Getal(j[i]["id"]);
    c.naam = Tekst(j[i]["name"]).Strip(wxString::both);
    c.beschrijving = ZonderHtml(Tekst(j[i]["description"]));
    c.icoon = Tekst(j[i]["icon_url"]).AfterLast('/');
    m_categorieen[c.id] = c;
  }
}

void Lvbhb::LeesLijst() {
  wxJSONValue j;
  if (!SchoonJson(Pad("ligplekken.json")) || !LeesJson(Pad("ligplekken.json"), &j)) return;
  m_plekken.clear();
  m_index.clear();
  for (int i = 0; i < j.Size(); i++) {
    wxJSONValue x = j[i];
    Ligplek p;
    p.id = (long)Getal(x["id"]);
    p.naam = Tekst(x["name"]).Strip(wxString::both);
    wxString kort = ZonderHtml(Tekst(x["description"]));
    wxString lang = ZonderHtml(Tekst(x["description_long"]));
    p.beschrijving = kort;
    if (!lang.IsEmpty() && lang != kort) p.beschrijving += (kort.IsEmpty() ? "" : "\n") + lang;
    p.lat = Getal(x["lat"]);
    p.lon = Getal(x["lng"]);
    p.cat = (int)Getal(x["categorie_id"]);
    p.diepgang_cm = (int)Getal(x["maximale_diepgang"]);
    p.plaats = Onbekend(Tekst(x["plaatsnaam"]));
    p.vaarwater = Onbekend(Tekst(x["vaarwater"]));
    p.bijgewerkt = Tekst(x["lastUpdate"]);
    if (p.id <= 0 || p.lat == 0 || p.lon == 0 || p.naam.IsEmpty()) continue;
    m_index[p.id] = m_plekken.size();
    m_plekken.push_back(p);
  }
}

void Lvbhb::LeesDetails() {
  wxJSONValue j;
  if (!wxFileExists(Pad("details.json")) || !LeesJson(Pad("details.json"), &j)) return;
  m_details.clear();
  for (const wxString& sleutel : j.GetMemberNames()) {
    long id;
    if (!sleutel.ToLong(&id)) continue;
    wxJSONValue x = j[sleutel];
    LigplekDetails d;
    d.bijgewerkt = Tekst(x["u"]);
    for (int i = 0; i < x["k"].Size(); i++)
      d.kenmerken.emplace_back(Tekst(x["k"][i][0]), Tekst(x["k"][i][1]));
    for (int i = 0; i < x["w"].Size(); i++)
      d.websites.emplace_back(Tekst(x["w"][i][0]), Tekst(x["w"][i][1]));
    m_details[id] = d;
  }
}

void Lvbhb::BewaarDetails() const {
  wxJSONValue j;
  for (const auto& kv : m_details) {
    wxJSONValue x;
    x["u"] = kv.second.bijgewerkt;
    wxJSONValue k, w;
    k.SetType(wxJSONTYPE_ARRAY);
    w.SetType(wxJSONTYPE_ARRAY);
    for (const auto& p : kv.second.kenmerken) {
      wxJSONValue r;
      r.Append(p.first);
      r.Append(p.second);
      k.Append(r);
    }
    for (const auto& p : kv.second.websites) {
      wxJSONValue r;
      r.Append(p.first);
      r.Append(p.second);
      w.Append(r);
    }
    x["k"] = k;
    x["w"] = w;
    j[wxString::Format("%ld", kv.first)] = x;
  }
  wxJSONWriter schrijver(wxJSONWRITER_NONE);
  wxString tekst;
  schrijver.Write(j, tekst);
  wxFFile f(Pad("details.json"), "wb");
  if (f.IsOpened()) f.Write(tekst, wxConvUTF8);
}

// ---------------------------------------------------------------------------
// Opvragen

const Ligplek* Lvbhb::Plek(long id) const {
  auto it = m_index.find(id);
  return it == m_index.end() ? nullptr : &m_plekken[it->second];
}

const LvbhbCategorie* Lvbhb::Categorie(int id) const {
  auto it = m_categorieen.find(id);
  return it == m_categorieen.end() ? nullptr : &it->second;
}

wxString Lvbhb::CategorieNaam(int id) const {
  const LvbhbCategorie* c = Categorie(id);
  return c ? c->naam : wxString("LVBHB-ligplek");
}

wxBitmap Lvbhb::Icoon(int cat, int maat) {
  auto sleutel = std::make_pair(cat, maat);
  auto it = m_iconen.find(sleutel);
  if (it != m_iconen.end()) return it->second;
  wxBitmap bm;
  const LvbhbCategorie* c = Categorie(cat);
  wxString pad = c ? Pad("iconen") + wxFileName::GetPathSeparator() + c->icoon : wxString();
  if (c && !c->icoon.IsEmpty() && wxFileExists(pad)) {
    wxImage img;
    if (img.LoadFile(pad, wxBITMAP_TYPE_PNG) && img.IsOk()) {
      double f = (double)maat / std::max(img.GetWidth(), img.GetHeight());
      img.Rescale(std::max(1, (int)(img.GetWidth() * f)), std::max(1, (int)(img.GetHeight() * f)),
                  wxIMAGE_QUALITY_HIGH);
      bm = wxBitmap(img);
    }
  }
  m_iconen[sleutel] = bm;  // ook een mislukte: niet elke keer opnieuw proberen
  return bm;
}

const LigplekDetails* Lvbhb::Details(long id, bool* actueel) const {
  auto it = m_details.find(id);
  if (it == m_details.end()) {
    if (actueel) *actueel = false;
    return nullptr;
  }
  if (actueel) {
    const Ligplek* p = Plek(id);
    *actueel = !p || p->bijgewerkt == it->second.bijgewerkt;
  }
  return &it->second;
}

bool Lvbhb::DetailsBezig(long id) const { return m_bezig.count(id) > 0; }

wxDateTime Lvbhb::LijstDatum() const {
  if (!wxFileExists(Pad("ligplekken.json"))) return wxDateTime();
  return wxFileName(Pad("ligplekken.json")).GetModificationTime();
}

void Lvbhb::Controleer(bool nu) {
  wxDateTime t = LijstDatum();
  bool oud = !t.IsValid() || wxDateTime::Now() - t > wxTimeSpan::Days(7);
  if (!nu && !oud && !m_categorieen.empty()) {
    // wel ontbrekende iconen nog ophalen
    for (const auto& kv : m_categorieen) {
      wxString pad = Pad("iconen") + wxFileName::GetPathSeparator() + kv.second.icoon;
      if (!kv.second.icoon.IsEmpty() && !wxFileExists(pad))
        Voeg({Taak::ICOON, wxString(SITE) + "/ligplek_img/" + kv.second.icoon, pad, 0}, false);
    }
    return;
  }
  if (!OCPN_isOnline()) return;
  Voeg({Taak::CATEGORIEEN, wxString(SITE) + "/lpow/api/categorie-list/", Pad("categorieen.nieuw"), 0},
       false);
  Voeg({Taak::LIJST, wxString(SITE) + "/lpow/api/ligplek-list/", Pad("ligplekken.nieuw"), 0}, false);
}

void Lvbhb::VraagDetails(long id, bool voorrang) {
  if (!Plek(id) || !OCPN_isOnline()) return;
  bool actueel = false;
  if (Details(id, &actueel) && actueel) return;
  if (m_bezig.count(id)) {
    if (!voorrang) return;
    // naar voren halen
    std::deque<Taak> eerst, rest;
    for (const auto& t : m_wachtrij) ((t.id == id) ? eerst : rest).push_back(t);
    m_wachtrij = eerst;
    m_wachtrij.insert(m_wachtrij.end(), rest.begin(), rest.end());
    return;
  }
  m_bezig.insert(id);
  wxString basis = wxString(SITE) + wxString::Format("/lpow/api/ligplek/%ld/", id);
  if (voorrang) {
    // omgekeerd vooraan zetten: eerst kenmerken, dan websites
    Voeg({Taak::WEBSITES, basis + "websites/", Pad("websites.nieuw"), id}, true);
    Voeg({Taak::KENMERKEN, basis + "karakterestieken/", Pad("kenmerken.nieuw"), id}, true);
  } else {
    Voeg({Taak::KENMERKEN, basis + "karakterestieken/", Pad("kenmerken.nieuw"), id}, false);
    Voeg({Taak::WEBSITES, basis + "websites/", Pad("websites.nieuw"), id}, false);
  }
}

void Lvbhb::Voeg(const Taak& t, bool voorrang) {
  if (voorrang)
    m_wachtrij.push_front(t);
  else
    m_wachtrij.push_back(t);
  if (!m_downloadt && !m_pauze.IsRunning()) Volgende();
}

void Lvbhb::Volgende() {
  if (m_downloadt || m_wachtrij.empty()) return;
  if (wacht && wacht()) {  // niet tegelijk met de vaarweggegevens downloaden
    m_pauze.StartOnce(3000);
    return;
  }
  m_huidig = m_wachtrij.front();
  m_wachtrij.pop_front();
  if (wxFileExists(m_huidig.bestand)) wxRemoveFile(m_huidig.bestand);
  m_downloadt = true;
  _OCPN_DLStatus s = OCPN_downloadFileBackground(m_huidig.url, m_huidig.bestand, this, &m_handle);
  if (s != OCPN_DL_STARTED && s != OCPN_DL_NO_ERROR) {
    m_downloadt = false;
    Klaar(m_huidig, false);
  }
}

void Lvbhb::OnDownload(wxEvent& e) {
  auto& ev = static_cast<OCPN_downloadEvent&>(e);
  if (ev.getDLEventCondition() != OCPN_DL_EVENT_TYPE_END) return;
  if (!m_downloadt) return;
  m_downloadt = false;
  Klaar(m_huidig, ev.getDLEventStatus() == OCPN_DL_NO_ERROR);
}

void Lvbhb::Klaar(const Taak& t, bool gelukt) {
  bool veranderd = false;
  wxJSONValue j;
  bool json = gelukt && t.soort != Taak::ICOON && SchoonJson(t.bestand) && LeesJson(t.bestand, &j);
  switch (t.soort) {
    case Taak::CATEGORIEEN:
    case Taak::LIJST: {
      // alleen een echte lijst vervangt de bewaarde
      if (json && j.IsArray() && j.Size() > 0) {
        wxString doel = Pad(t.soort == Taak::LIJST ? "ligplekken.json" : "categorieen.json");
        wxRenameFile(t.bestand, doel, true);
        if (t.soort == Taak::LIJST) {
          LeesLijst();
        } else {
          LeesCategorieen();
          m_iconen.clear();
          for (const auto& kv : m_categorieen) {
            wxString pad = Pad("iconen") + wxFileName::GetPathSeparator() + kv.second.icoon;
            if (!kv.second.icoon.IsEmpty() && !wxFileExists(pad))
              Voeg({Taak::ICOON, wxString(SITE) + "/ligplek_img/" + kv.second.icoon, pad, 0},
                   false);
          }
        }
        veranderd = true;
      }
      break;
    }
    case Taak::ICOON:
      if (gelukt) {
        m_iconen.clear();
        veranderd = true;
      } else if (wxFileExists(t.bestand)) {
        wxRemoveFile(t.bestand);
      }
      break;
    case Taak::KENMERKEN: {
      LigplekDetails d;
      const Ligplek* p = Plek(t.id);
      d.bijgewerkt = p ? p->bijgewerkt : wxString();
      if (json && j.IsArray()) {
        for (int i = 0; i < j.Size(); i++) {
          wxString naam = Tekst(j[i]["karakterestiek_name"]).Strip(wxString::both);
          wxString tekst = ZonderHtml(Tekst(j[i]["description"]));
          // geen persoonsgegevens van de aanmelder
          if (naam.Lower().StartsWith("aanmelder") || tekst.IsEmpty()) continue;
          if (naam == "Plaatsnaam" || naam == "Vaarwater") continue;  // staat al bij de plek
          d.kenmerken.emplace_back(naam, tekst);
        }
        m_half[t.id] = d;
      } else {
        m_bezig.erase(t.id);  // mislukt: websites ook niet meer
        for (auto it = m_wachtrij.begin(); it != m_wachtrij.end();)
          it = it->id == t.id ? m_wachtrij.erase(it) : it + 1;
      }
      break;
    }
    case Taak::WEBSITES: {
      auto h = m_half.find(t.id);
      if (h != m_half.end()) {
        LigplekDetails d = h->second;
        if (json && j.IsArray())
          for (int i = 0; i < j.Size(); i++) {
            wxString url = Tekst(j[i]["url"]).Strip(wxString::both);
            if (url.IsEmpty()) continue;
            wxString naam = Tekst(j[i]["caption"]).Strip(wxString::both);
            d.websites.emplace_back(naam.IsEmpty() ? url : naam, url);
          }
        m_details[t.id] = d;
        m_half.erase(h);
        BewaarDetails();
        veranderd = true;
      }
      m_bezig.erase(t.id);
      break;
    }
  }
  if (t.soort != Taak::ICOON && wxFileExists(t.bestand) &&
      (t.soort == Taak::KENMERKEN || t.soort == Taak::WEBSITES || !json))
    wxRemoveFile(t.bestand);
  if (veranderd && gewijzigd) gewijzigd();
  if (!m_wachtrij.empty()) m_pauze.StartOnce(PAUZE_MS);
}
