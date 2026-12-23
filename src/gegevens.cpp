// Vaarroute plugin: vaarweggegevens van Rijkswaterstaat (FIS) aan boord.
// License: GPLv3+
#include "gegevens.h"

#include <string>

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/jsonreader.h>
#include <wx/jsonval.h>
#include <wx/textfile.h>

#include "ocpn_plugin.h"

#define U(s) wxString::FromUTF8(s)

namespace {

const char* BASIS = "https://geo.rijkswaterstaat.nl/arcgis/rest/services/GDR/fis_vnds/MapServer";
const int PAGINA = 2000;
const char* DIENST = "https://www.vaarweginformatie.nl/wfswms/dataservice/1.4";
const int DIENST_PAGINA = 250;

/// Percent-codering voor een URL-parameter.
wxString Codeer(const wxString& s) {
  wxString uit;
  const wxScopedCharBuffer utf8 = s.utf8_str();
  for (const char* p = utf8.data(); *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
      uit += (char)c;
    else
      uit += wxString::Format("%%%02X", c);
  }
  return uit;
}

wxString VersieUrl(const Laag& l) {
  if (l.dataservice) return wxString(DIENST) + "/geogeneration";
  return wxString::Format("%s/%d/query?where=%s&outStatistics=%s&f=json", BASIS, l.id,
                          Codeer("1=1"),
                          Codeer("[{\"statisticType\":\"max\",\"onStatisticField\":"
                                 "\"geogeneration\",\"outStatisticFieldName\":\"g\"}]"));
}

wxString PaginaUrl(const Laag& l, int pagina, long versie) {
  if (l.dataservice)
    return wxString::Format("%s/%ld/%s?offset=%d&count=%d", DIENST, versie, l.velden,
                            pagina * DIENST_PAGINA, DIENST_PAGINA);
  wxString u = wxString::Format(
      "%s/%d/query?where=%s&outFields=%s&returnGeometry=%s&outSR=4326&f=%s"
      "&resultOffset=%d&resultRecordCount=%d&orderByFields=objectid",
      BASIS, l.id, Codeer("1=1"), Codeer(l.velden), l.geometrie ? "true" : "false",
      l.geometrie ? "geojson" : "json", pagina * PAGINA, PAGINA);
  if (l.geometrie) {
    u += "&geometryPrecision=6";
    if (l.vereenvoudig > 0)
      u += "&maxAllowableOffset=" + wxString::FromCDouble(l.vereenvoudig);
  }
  return u;
}

}  // namespace

/// Zet \uXXXX-codes in JSON om in gewone UTF-8-tekens (de JSON-lezer van
/// OpenCPN struikelt bijvoorbeeld over \u20AC, het euroteken). Aanhalingstekens,
/// backslashes en stuurtekens blijven als code staan.
bool SchoonJson(const wxString& pad) {
  wxFFile in(pad, "rb");
  if (!in.IsOpened()) return false;
  std::string s;
  s.resize(in.Length());
  if (in.Read(&s[0], s.size()) != s.size()) return false;
  in.Close();
  auto hex = [&](size_t p, unsigned* v) {
    if (p + 4 > s.size()) return false;
    *v = 0;
    for (size_t k = p; k < p + 4; k++) {
      char c = s[k];
      *v <<= 4;
      if (c >= '0' && c <= '9') *v |= c - '0';
      else if (c >= 'a' && c <= 'f') *v |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') *v |= c - 'A' + 10;
      else return false;
    }
    return true;
  };
  std::string uit;
  uit.reserve(s.size());
  bool veranderd = false;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] != '\\' || i + 1 >= s.size()) {
      uit += s[i];
      continue;
    }
    unsigned cp;
    if (s[i + 1] == 'u' && hex(i + 2, &cp) && cp >= 0x20 && cp != '"' && cp != '\\') {
      size_t lengte = 6;
      if (cp >= 0xD800 && cp <= 0xDBFF) {  // surrogaatpaar
        unsigned laag;
        if (i + 12 <= s.size() && s[i + 6] == '\\' && s[i + 7] == 'u' && hex(i + 8, &laag) &&
            laag >= 0xDC00 && laag <= 0xDFFF) {
          cp = 0x10000 + ((cp - 0xD800) << 10) + (laag - 0xDC00);
          lengte = 12;
        } else {
          cp = 0xFFFD;
        }
      }
      if (cp < 0x80) {
        uit += (char)cp;
      } else if (cp < 0x800) {
        uit += (char)(0xC0 | (cp >> 6));
        uit += (char)(0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
        uit += (char)(0xE0 | (cp >> 12));
        uit += (char)(0x80 | ((cp >> 6) & 0x3F));
        uit += (char)(0x80 | (cp & 0x3F));
      } else {
        uit += (char)(0xF0 | (cp >> 18));
        uit += (char)(0x80 | ((cp >> 12) & 0x3F));
        uit += (char)(0x80 | ((cp >> 6) & 0x3F));
        uit += (char)(0x80 | (cp & 0x3F));
      }
      i += lengte - 1;
      veranderd = true;
    } else {  // andere escape (\n, \", \\ ...) ongewijzigd overnemen
      uit += s[i];
      uit += s[i + 1];
      i++;
    }
  }
  if (!veranderd) return true;
  wxFFile f(pad, "wb");
  return f.IsOpened() && f.Write(uit.data(), uit.size()) == uit.size();
}

bool LeesJson(const wxString& pad, wxJSONValue* uit) {
  wxFFile f(pad, "rb");
  wxString inhoud;
  if (!f.IsOpened() || !f.ReadAll(&inhoud, wxConvUTF8)) return false;
  wxJSONReader lezer;
  return lezer.Parse(inhoud, uit) == 0;
}

wxString Datum(const wxDateTime& t) {
  static const char* M[12] = {"jan", "feb", "mrt", "apr", "mei", "jun",
                              "jul", "aug", "sep", "okt", "nov", "dec"};
  return wxString::Format("%d %s %02d:%02d", t.GetDay(), M[t.GetMonth()], t.GetHour(),
                          t.GetMinute());
}

const std::vector<Laag> LAGEN = {
    {"vaarwegvak", 58,
     "id,fairwayid,startjunctionid,endjunctionid,routeid,routekmbegin,routekmend,length", true, 0},
    {"vaarwegjunctie", 24, "id", true, 0},
    {"brug", 3,
     "id,name,fairwaysectionid,isrsid,operatingtimesid,phonenumber,city,note,routekmbegin,"
     "isremotecontrolled",
     true, 0},
    {"opening", 15,
     "id,name,parentid,parentgeotype,fairwaysectionid,type,clearanceheightclosed,heightclosed,"
     "width,isrsid,note",
     true, 0},
    {"sluis", 64,
     "id,name,fairwaysectionid,isrsid,operatingtimesid,phonenumber,city,note,routekmbegin,"
     "isremotecontrolled",
     true, 0.0002},
    {"sluiskolk", 65, "id,name,parentid,fairwaysectionid,length,width,gatewidth,isrsid,note", false,
     0},
    {"max_afmeting", 37,
     "id,routeid,routekmbegin,routekmend,generallength,generalwidth,generalheight,generaldepth,"
     "note",
     false, 0},
    {"meldpunt", 14, "parentid,vhfchannels", false, 0},
    {"vaarweg", 55, "id,name", false, 0},
    {"vts_sector", 67, "id,name,vhfchannel,headofficeid", true, 0.0005},
    {"vts_centrale", 28, "id,name,telephonenumber", false, 0},
    {"isrs", 9, "id,code", false, 0},
    // bedieningstijden komen uit de FIS-dataservice; velden = soort gegevens
    {"bediening", 0, "operatingtimes", false, 0, true},
};

Gegevens::Gegevens(const wxString& map) : m_map(map) {
  wxFileName::Mkdir(m_map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  LeesVersies();
  Connect(wxEVT_DOWNLOAD_EVENT, (wxObjectEventFunction)(wxEventFunction)&Gegevens::OnDownload);
}

Gegevens::~Gegevens() {
  Stop();
  Disconnect(wxEVT_DOWNLOAD_EVENT, (wxObjectEventFunction)(wxEventFunction)&Gegevens::OnDownload);
}

void Gegevens::Stop() {
  if (m_downloadt) OCPN_cancelDownloadFileBackground(m_handle);
  m_downloadt = false;
  m_stap = KLAAR;
}

wxString Gegevens::Tijdelijk() const {
  return m_map + wxFileName::GetPathSeparator() + "nieuw";
}

wxDateTime Gegevens::LaatsteControle() const {
  wxTextFile f(m_map + wxFileName::GetPathSeparator() + "controle.txt");
  wxDateTime t;
  if (f.Exists() && f.Open() && f.GetLineCount() > 0) t.ParseISOCombined(f.GetLine(0));
  return t;
}

wxArrayString Gegevens::Bestanden(const wxString& laag) const {
  wxArrayString uit;
  for (int i = 0;; i++) {
    wxString pad = m_map + wxFileName::GetPathSeparator() + wxString::Format("%s.%d.json", laag, i);
    if (!wxFileExists(pad)) break;
    uit.Add(pad);
  }
  return uit;
}

bool Gegevens::Compleet() const {
  for (const auto& l : LAGEN)
    if (!l.dataservice && Bestanden(l.naam).IsEmpty()) return false;
  return true;
}

bool Gegevens::AllesAanwezig() const {
  for (const auto& l : LAGEN)
    if (Bestanden(l.naam).IsEmpty()) return false;
  return true;
}

void Gegevens::LeesVersies() {
  m_versies.clear();
  wxTextFile f(m_map + wxFileName::GetPathSeparator() + "versies.txt");
  if (!f.Exists() || !f.Open()) return;
  for (size_t i = 0; i < f.GetLineCount(); i++) {
    wxString r = f.GetLine(i);
    long v;
    if (r.AfterFirst('=').ToLong(&v)) m_versies[r.BeforeFirst('=')] = v;
  }
}

void Gegevens::BewaarVersies() {
  wxFFile f(m_map + wxFileName::GetPathSeparator() + "versies.txt", "w");
  if (!f.IsOpened()) return;
  for (const auto& kv : m_versies) f.Write(wxString::Format("%s=%ld\n", kv.first, kv.second));
}

// ---------------------------------------------------------------------------

void Gegevens::Controleer(bool nu) {
  if (Bezig()) return;
  wxDateTime laatst = LaatsteControle();
  if (!nu && laatst.IsValid() && AllesAanwezig() &&
      wxDateTime::Now() - laatst < wxTimeSpan::Hours(24)) {
    if (melding) melding(U("Vaarweggegevens gecontroleerd ") + Datum(laatst), true, false);
    return;
  }
  if (!OCPN_isOnline()) {
    if (melding)
      melding(laatst.IsValid() ? U("Geen internet · gegevens van ") + Datum(laatst)
                               : U("Geen internet · nog geen vaarweggegevens"),
              true, false);
    return;
  }
  m_stap = VERSIES;
  m_index = 0;
  m_nieuw.clear();
  m_vernieuwd = false;
  m_geforceerd = nu;
  if (melding) melding(U("Controleren op nieuwe vaarweggegevens…"), false, false);
  VolgendeVersie();
}

void Gegevens::Download(const wxString& url, const wxString& bestand) {
  wxFileName::Mkdir(wxFileName(bestand).GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  if (wxFileExists(bestand)) wxRemoveFile(bestand);
  m_huidig_bestand = bestand;
  m_downloadt = true;
  _OCPN_DLStatus s = OCPN_downloadFileBackground(url, bestand, this, &m_handle);
  if (s != OCPN_DL_STARTED && s != OCPN_DL_NO_ERROR) {
    m_downloadt = false;
    Afronden(false, U("Downloaden kon niet starten"));
  }
}

void Gegevens::VolgendeVersie() {
  if (m_index >= LAGEN.size()) {
    // welke lagen zijn nieuw of ontbreken?
    m_teladen.clear();
    for (size_t i = 0; i < LAGEN.size(); i++) {
      wxString n = LAGEN[i].naam;
      auto oud = m_versies.find(n);
      bool anders = oud == m_versies.end() || oud->second != m_nieuw[n];
      if (LAGEN[i].dataservice && anders && !Bestanden(n).IsEmpty() && !m_geforceerd) {
        // het versienummer van de dataservice verandert bijna dagelijks (ook door
        // stremmingen); de bedieningstijden zelf zelden: hooguit 1x per week ophalen
        wxDateTime t = wxFileName(Bestanden(n)[0]).GetModificationTime();
        if (t.IsValid() && wxDateTime::Now() - t < wxTimeSpan::Days(7)) anders = false;
      }
      if (anders || Bestanden(n).IsEmpty()) m_teladen.push_back(i);
    }
    if (m_teladen.empty()) {
      Afronden(true, "");
      return;
    }
    m_stap = LADEN;
    m_teladen_i = 0;
    m_pagina = 0;
    VolgendePagina();
    return;
  }
  const Laag& l = LAGEN[m_index];
  Download(VersieUrl(l), Tijdelijk() + wxFileName::GetPathSeparator() + "versie_" + l.naam + ".json");
}

void Gegevens::VolgendePagina() {
  const Laag& l = LAGEN[m_teladen[m_teladen_i]];
  if (melding)
    melding(U("Vaarweggegevens ophalen: ") + l.naam +
                wxString::Format(" (%d van %d)", (int)m_teladen_i + 1, (int)m_teladen.size()) + U("…"),
            false, false);
  Download(PaginaUrl(l, m_pagina, m_nieuw[l.naam]), Tijdelijk() + wxFileName::GetPathSeparator() +
                                        wxString::Format("%s.%d.json", l.naam, m_pagina));
}

void Gegevens::OnDownload(wxEvent& e) {
  auto& ev = static_cast<OCPN_downloadEvent&>(e);
  if (ev.getDLEventCondition() != OCPN_DL_EVENT_TYPE_END) return;
  m_downloadt = false;
  if (m_stap == KLAAR) return;  // gestopt
  if (ev.getDLEventStatus() != OCPN_DL_NO_ERROR) {
    Afronden(false, U("Ophalen mislukt"));
    return;
  }
  wxJSONValue j;
  if (!SchoonJson(m_huidig_bestand) || !LeesJson(m_huidig_bestand, &j) || j.HasMember("error")) {
    Afronden(false, U("Onverwacht antwoord van Rijkswaterstaat"));
    return;
  }

  if (m_stap == VERSIES) {
    const Laag& l = LAGEN[m_index];
    wxJSONValue a = l.dataservice ? j["GeoGeneration"] : j["features"][0]["attributes"]["g"];
    m_nieuw[l.naam] = a.IsInt() ? a.AsInt() : a.IsLong() ? (long)a.AsLong() : -1;
    wxRemoveFile(m_huidig_bestand);
    m_index++;
    VolgendeVersie();
    return;
  }

  // LADEN: volle pagina → er komt nog meer
  const Laag& l = LAGEN[m_teladen[m_teladen_i]];
  bool meer = l.dataservice
                  ? j["Result"].Size() >= DIENST_PAGINA &&
                        (m_pagina + 1) * DIENST_PAGINA < (int)j["TotalCount"].AsInt()
                  : j["features"].Size() >= PAGINA;
  if (meer) {
    m_pagina++;
    VolgendePagina();
    return;
  }
  // laag compleet: oude bestanden vervangen door de nieuwe
  for (const auto& oud : Bestanden(l.naam)) wxRemoveFile(oud);
  for (int p = 0; p <= m_pagina; p++) {
    wxString naam = wxString::Format("%s.%d.json", l.naam, p);
    wxRenameFile(Tijdelijk() + wxFileName::GetPathSeparator() + naam,
                 m_map + wxFileName::GetPathSeparator() + naam, true);
  }
  m_versies[l.naam] = m_nieuw[l.naam];
  BewaarVersies();
  m_vernieuwd = true;
  m_teladen_i++;
  m_pagina = 0;
  if (m_teladen_i >= m_teladen.size())
    Afronden(true, "");
  else
    VolgendePagina();
}

void Gegevens::Afronden(bool gelukt, const wxString& fout) {
  m_stap = KLAAR;
  wxDateTime nu = wxDateTime::Now();
  if (gelukt) {
    wxFFile f(m_map + wxFileName::GetPathSeparator() + "controle.txt", "w");
    if (f.IsOpened()) f.Write(nu.FormatISOCombined() + "\n");
  }
  if (!melding) return;
  if (gelukt)
    melding((m_vernieuwd ? U("Vaarweggegevens bijgewerkt ") : U("Vaarweggegevens actueel · gecontroleerd ")) +
                Datum(nu),
            true, m_vernieuwd);
  else {
    wxDateTime laatst = LaatsteControle();
    melding(fout + (laatst.IsValid() ? U(" · gegevens van ") + Datum(laatst) : wxString()), true,
            false);
  }
}
