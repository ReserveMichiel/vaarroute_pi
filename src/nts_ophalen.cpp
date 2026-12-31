#include "nts_ophalen.h"

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/textfile.h>
#include <wx/timer.h>
#include <wx/utils.h>

#include <cstdlib>
#include <regex>

#ifdef __WXMSW__
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

#define U8(s) wxString::FromUTF8(s)

namespace {

const char* URL = "https://www.vaarweginformatie.nl/fdd/nts40";
const int PER_PAGINA = 100;

std::string Vraag(const wxDateTime& van, const wxDateTime& tot, int offset) {
  return std::string(
             "<soapenv:Envelope xmlns:soapenv=\"http://schemas.xmlsoap.org/soap/envelope/\" "
             "xmlns:ms=\"http://www.ris.eu/nts.ms/2.0.4.0\" xmlns:nts=\"http://www.ris.eu/nts/4.0.4.0\">"
             "<soapenv:Header/><soapenv:Body><ms:get_messages_query>"
             "<ms:message_type>FTM</ms:message_type><ms:validity_period><nts:date_start>") +
         van.FormatISODate().ToStdString() + "</nts:date_start><nts:date_end>" +
         tot.FormatISODate().ToStdString() +
         "</nts:date_end></ms:validity_period><ms:paging_request><ms:offset>" +
         std::to_string(offset) + "</ms:offset><ms:limit>" + std::to_string(PER_PAGINA) +
         "</ms:limit><ms:total_count>true</ms:total_count></ms:paging_request>"
         "</ms:get_messages_query></soapenv:Body></soapenv:Envelope>";
}

wxString Pad(const wxString& map, const wxString& naam) {
  return wxFileName(map, naam).GetFullPath();
}

}  // namespace

#ifdef __WXMSW__
static bool Verzoek(const wchar_t* methode, const wxString& url, const std::string& body,
                    const wchar_t* kop, std::string* antwoord, wxString* fout) {
  URL_COMPONENTS u = {sizeof(u)};
  wchar_t host[256] = {0}, pad[1024] = {0};
  u.lpszHostName = host;
  u.dwHostNameLength = 255;
  u.lpszUrlPath = pad;
  u.dwUrlPathLength = 1023;
  std::wstring w = url.ToStdWstring();
  if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u)) {
    *fout = "ongeldig adres";
    return false;
  }
  bool ok = false;
  HINTERNET s = WinHttpOpen(L"vaarroute_pi", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  HINTERNET c = s ? WinHttpConnect(s, host, u.nPort, 0) : nullptr;
  HINTERNET r = c ? WinHttpOpenRequest(c, methode, pad, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                  : nullptr;
  if (r) {
    WinHttpSetTimeouts(r, 15000, 15000, 30000, 60000);
    if (WinHttpSendRequest(r, kop ? kop : WINHTTP_NO_ADDITIONAL_HEADERS, kop ? (DWORD)-1L : 0,
                           body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
                           (DWORD)body.size(), (DWORD)body.size(), 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
      DWORD code = 0, len = sizeof(code);
      WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
      antwoord->clear();
      for (;;) {
        DWORD n = 0;
        if (!WinHttpQueryDataAvailable(r, &n) || n == 0) break;
        std::string buf(n, '\0');
        DWORD gelezen = 0;
        if (!WinHttpReadData(r, &buf[0], n, &gelezen)) break;
        antwoord->append(buf.data(), gelezen);
      }
      ok = code == 200;
      if (!ok) *fout = wxString::Format("antwoord %lu", (unsigned long)code);
    } else {
      *fout = wxString::Format("geen verbinding (fout %lu)", (unsigned long)GetLastError());
    }
  } else {
    *fout = "geen verbinding";
  }
  if (r) WinHttpCloseHandle(r);
  if (c) WinHttpCloseHandle(c);
  if (s) WinHttpCloseHandle(s);
  return ok;
}

bool NtsPost(const wxString& url, const std::string& body, std::string* antwoord, wxString* fout) {
  return Verzoek(L"POST", url, body,
                 L"Content-Type: text/xml; charset=utf-8\r\nSOAPAction: \"http://www.ris.eu/nts.ms/get_messages\"\r\n",
                 antwoord, fout);
}

bool HttpGet(const wxString& url, std::string* antwoord, wxString* fout) {
  return Verzoek(L"GET", url, std::string(), nullptr, antwoord, fout);
}
#else
// Elders (ontwikkeling/test onder Linux): curl.
bool NtsPost(const wxString& url, const std::string& body, std::string* antwoord, wxString* fout) {
  wxString in = wxFileName::CreateTempFileName("nts"), uit = wxFileName::CreateTempFileName("nts");
  {
    wxFFile f(in, "wb");
    f.Write(body.data(), body.size());
  }
  wxString cmd = "curl -s -f --max-time 60 -H \"Content-Type: text/xml\" --data-binary @\"" + in +
                 "\" -o \"" + uit + "\" " + url;
  int rc = std::system(cmd.utf8_str());  // wxExecute mag niet buiten de hoofddraad
  bool ok = rc == 0;
  if (ok) {
    wxFFile f(uit, "rb");
    wxFileOffset n = f.Length();
    antwoord->assign(n > 0 ? (size_t)n : 0, '\0');
    if (n > 0) f.Read(&(*antwoord)[0], n);
  } else {
    *fout = wxString::Format("curl fout %d", rc);
  }
  wxRemoveFile(in);
  wxRemoveFile(uit);
  return ok;
}

bool HttpGet(const wxString& url, std::string* antwoord, wxString* fout) {
  wxString uit = wxFileName::CreateTempFileName("get");
  wxString cmd = "curl -s -f -L --max-time 300 -o \"" + uit + "\" \"" + url + "\"";
  int rc = std::system(cmd.utf8_str());
  bool ok = rc == 0;
  if (ok) {
    wxFFile f(uit, "rb");
    wxFileOffset n = f.Length();
    antwoord->assign(n > 0 ? (size_t)n : 0, '\0');
    if (n > 0) f.Read(&(*antwoord)[0], n);
  } else {
    *fout = wxString::Format("curl fout %d", rc);
  }
  wxRemoveFile(uit);
  return ok;
}
#endif

NtsOphalen::NtsOphalen(const wxString& map) : m_map(map) {
  m_timer.SetOwner(this);
  Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Controleer(m_nu); }, m_timer.GetId());
}

NtsOphalen::~NtsOphalen() { Stop(); }

void NtsOphalen::Stop() {
  m_timer.Stop();
  m_stop = true;
  if (m_draad.joinable()) m_draad.join();
  m_bezig = false;
}

wxDateTime NtsOphalen::LaatsteControle() const {
  wxTextFile f(Pad(m_map, "datum.txt"));
  wxDateTime t;
  if (f.Exists() && f.Open() && f.GetLineCount() > 0) t.ParseISOCombined(f.GetLine(0));
  return t;
}

wxDateTime NtsOphalen::Tot() const {
  wxTextFile f(Pad(m_map, "datum.txt"));
  wxDateTime t;
  if (f.Exists() && f.Open() && f.GetLineCount() > 1) t.ParseISODate(f.GetLine(1));
  return t;
}

void NtsOphalen::Controleer(bool nu) {
  if (m_bezig) return;
  wxDateTime t = LaatsteControle();
  if (!nu && t.IsValid() && (wxDateTime::Now() - t).GetHours() < 24) return;
  if (wacht && wacht()) {  // er downloadt al iets: over 15 s nog eens
    if (++m_pogingen > 40) return;
    m_nu = m_nu || nu;
    m_timer.StartOnce(15000);
    return;
  }
  m_pogingen = 0;
  m_nu = false;
  if (m_draad.joinable()) m_draad.join();
  m_bezig = true;
  m_stop = false;
  wxDateTime van = wxDateTime::Today() - wxDateSpan::Day();
  wxDateTime tot = wxDateTime::Today() + wxDateSpan::Days(120);
  Meld(U8("Scheepvaartberichten ophalen…"), false, false);
  m_draad = std::thread([this, van, tot] { Werk(van, tot); });
}

void NtsOphalen::Meld(const wxString& tekst, bool klaar, bool vernieuwd) {
  if (klaar) m_bezig = false;
  CallAfter([this, tekst, klaar, vernieuwd] {
    if (melding) melding(tekst, klaar, vernieuwd);
  });
}

void NtsOphalen::Werk(wxDateTime van, wxDateTime tot) {
  wxFileName::Mkdir(m_map, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  wxString nieuw = Pad(m_map, "nieuw");
  wxFileName::Mkdir(nieuw, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
  int totaal = -1, pagina = 0;
  for (int offset = 0; totaal < 0 || offset < totaal; offset += PER_PAGINA, pagina++) {
    if (m_stop) return;
    std::string antwoord;
    wxString fout;
    if (!NtsPost(URL, Vraag(van, tot, offset), &antwoord, &fout)) {
      Meld("Scheepvaartberichten niet opgehaald: " + fout, true, false);
      return;
    }
    if (totaal < 0) {
      std::smatch m;
      static const std::regex re("total_count>\\s*([0-9]+)\\s*<");
      if (!std::regex_search(antwoord, m, re)) {
        Meld("Scheepvaartberichten: onverwacht antwoord", true, false);
        return;
      }
      totaal = std::stoi(m[1]);
    }
    wxFFile f(Pad(nieuw, wxString::Format("pagina.%d.xml", pagina)), "wb");
    if (!f.IsOpened() || !f.Write(antwoord.data(), antwoord.size())) {
      Meld("Scheepvaartberichten: kan niet opslaan", true, false);
      return;
    }
    f.Close();
    if (pagina > 50) break;  // veiligheidsgrens
    if (totaal > PER_PAGINA)
      Meld(wxString::Format(U8("Scheepvaartberichten ophalen… %d%%"),
                            (std::min)(100, (offset + PER_PAGINA) * 100 / (std::max)(1, totaal))),
           false, false);
    wxMilliSleep(300);  // de dienst niet belasten
  }
  // oude pagina's vervangen door de nieuwe
  wxArrayString oud;
  wxDir::GetAllFiles(m_map, &oud, "pagina.*.xml", wxDIR_FILES);
  for (const auto& p : oud) wxRemoveFile(p);
  wxArrayString nieuwe;
  wxDir::GetAllFiles(nieuw, &nieuwe, "pagina.*.xml", wxDIR_FILES);
  for (const auto& p : nieuwe) wxRenameFile(p, Pad(m_map, wxFileName(p).GetFullName()));
  wxRmdir(nieuw);
  wxTextFile d(Pad(m_map, "datum.txt"));
  if (d.Exists()) d.Open(); else d.Create();
  d.Clear();
  d.AddLine(wxDateTime::Now().FormatISOCombined());
  d.AddLine(tot.FormatISODate());
  d.Write();
  d.Close();
  Meld(wxString::Format("%d scheepvaartberichten opgehaald", totaal), true, true);
}
