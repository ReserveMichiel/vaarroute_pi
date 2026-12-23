// Vaarroute plugin: scheepvaartberichten (NtS 4.0) lezen en beoordelen.
// License: GPLv3+
#include "nts.h"

#include <cstdlib>

#include <algorithm>
#include <set>

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/sstream.h>
#include <wx/xml/xml.h>

#define U(s) wxString::FromUTF8(s)

namespace {

/// Naam zonder voorvoegsel: "ns2:ftm" -> "ftm".
wxString Naam(const wxXmlNode* n) { return n->GetName().AfterLast(':'); }

const wxXmlNode* Kind(const wxXmlNode* n, const char* naam) {
  for (const wxXmlNode* k = n ? n->GetChildren() : nullptr; k; k = k->GetNext())
    if (k->GetType() == wxXML_ELEMENT_NODE && Naam(k) == naam) return k;
  return nullptr;
}

std::vector<const wxXmlNode*> Kinderen(const wxXmlNode* n, const char* naam) {
  std::vector<const wxXmlNode*> uit;
  for (const wxXmlNode* k = n ? n->GetChildren() : nullptr; k; k = k->GetNext())
    if (k->GetType() == wxXML_ELEMENT_NODE && Naam(k) == naam) uit.push_back(k);
  return uit;
}

wxString Tekst(const wxXmlNode* n, const char* naam) {
  const wxXmlNode* k = Kind(n, naam);
  return k ? k->GetNodeContent().Strip(wxString::both) : wxString();
}

/// "2027-02-15+01:00" -> datum
wxDateTime LeesDatum(const wxString& s) {
  wxDateTime d;
  if (s.Length() >= 10 && d.ParseISODate(s.Left(10))) return d;
  return wxDateTime();
}

/// "20:00:00" -> 1200
int Minuten(const wxString& s) {
  long u, m;
  if (s.Length() >= 5 && s.Left(2).ToLong(&u) && s.Mid(3, 2).ToLong(&m)) return (int)(u * 60 + m);
  return -1;
}

/// "52 31.7423 N" -> 52,5290
double Graden(const wxString& s) {
  wxArrayString d = wxSplit(s.Strip(wxString::both), ' ');
  if (d.size() < 2) return 0;
  double g = 0, m = 0;
  d[0].ToCDouble(&g);
  d[1].ToCDouble(&m);
  double v = g + m / 60.0;
  if (d.size() > 2 && (d[2] == "S" || d[2] == "W")) v = -v;
  return v;
}

NtsBeperking LeesBeperking(const wxXmlNode* l, const NtsBericht& b) {
  NtsBeperking x;
  x.code = Tekst(l, "limitation_code");
  for (const wxXmlNode* p : Kinderen(l, "limitation_period")) {
    NtsPeriode q;
    q.van = LeesDatum(Tekst(p, "date_start"));
    q.tot = LeesDatum(Tekst(p, "date_end"));
    q.tijd_van = Minuten(Tekst(p, "time_start"));
    q.tijd_tot = Minuten(Tekst(p, "time_end"));
    q.interval = Tekst(p, "interval_code");
    // zonder interval: doorlopend van begindatum+tijd tot einddatum+tijd
    if (q.interval.IsEmpty()) q.interval = "CON";
    x.perioden.push_back(q);
  }
  if (x.perioden.empty()) {  // geen eigen tijdvak: dat van het bericht
    NtsPeriode q;
    q.van = b.van;
    q.tot = b.tot;
    q.interval = "CON";
    x.perioden.push_back(q);
  }
  wxString w = Tekst(l, "value");
  double v;
  if (!w.IsEmpty() && w.ToCDouble(&v)) x.waarde = v;
  x.eenheid = Tekst(l, "unit");
  x.indicatie = Tekst(l, "indication_code");
  x.positie = Tekst(l, "position_code");
  return x;
}

NtsObject LeesObject(const wxXmlNode* o, bool traject, const NtsBericht& b) {
  NtsObject x;
  x.traject = traject;
  const wxXmlNode* g = Kind(o, "geo_object");
  for (const wxXmlNode* i : Kinderen(g, "id")) {
    wxString c = i->GetNodeContent().Strip(wxString::both);
    if (!c.IsEmpty() && x.isrs.Index(c) == wxNOT_FOUND) x.isrs.Add(c);
  }
  x.naam = Tekst(g, "name");
  x.soort = Tekst(g, "type_code");
  x.vaarweg = Tekst(g, "fairway_name");
  for (const wxXmlNode* c : Kinderen(g, "coordinate")) {
    NtsPlek p;
    p.lat = Graden(Tekst(c, "lat"));
    p.lon = Graden(Tekst(c, "long"));
    if (p.lat != 0 && p.lon != 0) x.plekken.push_back(p);
  }
  for (const wxXmlNode* l : Kinderen(o, "limitation")) x.beperkingen.push_back(LeesBeperking(l, b));
  return x;
}

bool OpDag(const NtsPeriode& p, const wxDateTime& d) {
  if (p.van.IsValid() && d.IsEarlierThan(p.van)) return false;
  if (p.tot.IsValid() && d.IsLaterThan(p.tot)) return false;
  return true;
}

/// Telt de herhaling van het tijdvak op deze weekdag mee?
bool Weekdag(const wxString& interval, const wxDateTime& d) {
  int w = d.GetWeekDay();  // 0 = zondag
  if (interval == "WRK") return w >= 1 && w <= 5;
  if (interval == "WKN") return w == 0 || w == 6;
  if (interval == "WRD") return w >= 1 && w <= 6;
  static const char* D[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  for (int i = 0; i < 7; i++)
    if (interval == D[i]) return w == i;
  return true;  // DAY, NTI, CON, leeg
}

/// Zet de minuten van dag d die onder periode p vallen.
void Dek(const NtsPeriode& p, const wxDateTime& d, std::vector<bool>* m) {
  auto zet = [&](int a, int b) {
    for (int i = std::max(0, a); i < std::min(1440, b); i++) (*m)[i] = true;
  };
  if (p.interval == "CON" || (p.tijd_van < 0 && p.tijd_tot < 0)) {
    // doorlopend van het begin tot het eind
    if (!OpDag(p, d)) return;
    int a = p.van.IsValid() && d.IsSameDate(p.van) && p.tijd_van >= 0 ? p.tijd_van : 0;
    int b = p.tot.IsValid() && d.IsSameDate(p.tot) && p.tijd_tot >= 0 ? p.tijd_tot : 1440;
    if (p.tijd_tot == 0 && p.tot.IsValid() && d.IsSameDate(p.tot)) b = 0;
    zet(a, b);
    return;
  }
  // elke dag (of bepaalde dagen) hetzelfde tijdvak, eventueel over middernacht
  int a = p.tijd_van < 0 ? 0 : p.tijd_van, b = p.tijd_tot < 0 ? 1440 : p.tijd_tot;
  if (OpDag(p, d) && Weekdag(p.interval, d)) {
    if (b > a)
      zet(a, b);
    else
      zet(a, 1440);
  }
  wxDateTime gisteren = d - wxDateSpan::Day();
  if (b <= a && OpDag(p, gisteren) && Weekdag(p.interval, gisteren)) zet(0, b);
}

const char* KORT_DAG[7] = {"zo", "ma", "di", "wo", "do", "vr", "za"};
const char* KORT_MAAND[12] = {"jan", "feb", "mrt", "apr", "mei", "jun",
                              "jul", "aug", "sep", "okt", "nov", "dec"};

wxString Dag(const wxDateTime& d, bool weekdag) {
  wxString s = wxString::Format("%d %s", d.GetDay(), KORT_MAAND[d.GetMonth()]);
  // ver weg in de tijd: het jaar erbij
  if (std::abs((d - wxDateTime::Today()).GetDays()) > 180) s += wxString::Format(" %d", d.GetYear());
  return weekdag ? wxString(KORT_DAG[d.GetWeekDay()]) + " " + s : s;
}
wxString Klok(int m) { return wxString::Format("%02d:%02d", m / 60 % 24, m % 60); }

}  // namespace

// ---------------------------------------------------------------------------

int NtsBerichten::LeesXml(const wxString& xml) {
  wxStringInputStream in(xml);
  wxXmlDocument doc;
  if (!doc.Load(in) || !doc.GetRoot()) return 0;
  // zoek de result_message-knopen, waar ze ook staan
  std::vector<const wxXmlNode*> stapel{doc.GetRoot()}, berichten;
  while (!stapel.empty()) {
    const wxXmlNode* n = stapel.back();
    stapel.pop_back();
    for (const wxXmlNode* k = n->GetChildren(); k; k = k->GetNext()) {
      if (k->GetType() != wxXML_ELEMENT_NODE) continue;
      if (Naam(k) == "result_message")
        berichten.push_back(k);
      else
        stapel.push_back(k);
    }
  }
  int n = 0;
  for (const wxXmlNode* r : berichten) {
    const wxXmlNode* f = Kind(r, "ftm");
    if (!f) continue;
    NtsBericht b;
    const wxXmlNode* nr = Kind(f, "nts_number");
    b.nummer = Tekst(nr, "year") + "/" + Tekst(nr, "number");
    long v = 0;
    Tekst(nr, "serial_number").ToLong(&v);
    b.volgnummer = (int)v;
    b.onderwerp = Tekst(f, "subject_code");
    b.reden = Tekst(f, "reason_code");
    b.inhoud = Tekst(f, "contents");
    b.bron = Tekst(f, "source");
    const wxXmlNode* geldig = Kind(f, "validity_period");
    b.van = LeesDatum(Tekst(geldig, "date_start"));
    b.tot = LeesDatum(Tekst(geldig, "date_end"));
    for (const wxXmlNode* c : Kinderen(f, "communication")) {
      wxString t = Tekst(c, "number");
      if (!t.IsEmpty() && Tekst(c, "communication_code") == "TE") {
        b.telefoon = t;
        break;
      }
    }
    for (const wxXmlNode* o : Kinderen(f, "object")) b.objecten.push_back(LeesObject(o, false, b));
    for (const wxXmlNode* o : Kinderen(f, "fairway_section"))
      b.objecten.push_back(LeesObject(o, true, b));
    m_berichten.push_back(b);
    n++;
  }
  Index();
  return n;
}

bool NtsBerichten::LeesMap(const wxString& map) {
  m_berichten.clear();
  bool iets = false;
  for (int i = 0;; i++) {
    wxString pad = map + wxFileName::GetPathSeparator() + wxString::Format("pagina.%d.xml", i);
    if (!wxFileExists(pad)) break;
    wxFFile f(pad, "rb");
    wxString t;
    if (f.IsOpened() && f.ReadAll(&t, wxConvUTF8)) {
      LeesXml(t);
      iets = true;
    }
    m_datum = wxFileName(pad).GetModificationTime();
  }
  Opschonen();
  return iets;
}

void NtsBerichten::Opschonen() {
  // per nummer het laatste volgnummer; is dat een intrekking, dan niets
  std::map<wxString, int> laatste;
  std::set<wxString> ingetrokken;
  for (const auto& b : m_berichten) {
    auto it = laatste.find(b.nummer);
    if (it == laatste.end() || b.volgnummer > it->second) laatste[b.nummer] = b.volgnummer;
    if (b.onderwerp == "CANCEL") ingetrokken.insert(b.nummer);
  }
  std::vector<NtsBericht> uit;
  std::set<std::pair<wxString, int>> gezien;
  for (const auto& b : m_berichten) {
    if (ingetrokken.count(b.nummer) || b.volgnummer != laatste[b.nummer]) continue;
    if (!gezien.insert({b.nummer, b.volgnummer}).second) continue;  // dubbel
    uit.push_back(b);
  }
  m_berichten.swap(uit);
  Index();
}

void NtsBerichten::Index() {
  m_isrs.clear();
  for (size_t i = 0; i < m_berichten.size(); i++)
    for (size_t j = 0; j < m_berichten[i].objecten.size(); j++)
      for (const auto& c : m_berichten[i].objecten[j].isrs) m_isrs.insert({c, {i, j}});
}

std::vector<std::pair<const NtsBericht*, const NtsObject*>> NtsBerichten::Voor(
    const wxString& isrs) const {
  std::vector<std::pair<const NtsBericht*, const NtsObject*>> uit;
  auto r = m_isrs.equal_range(isrs);
  for (auto it = r.first; it != r.second; ++it) {
    const NtsBericht& b = m_berichten[it->second.first];
    const NtsObject* o = &b.objecten[it->second.second];
    bool al = false;
    for (const auto& x : uit) al |= x.second == o;
    if (!al) uit.push_back({&b, o});
  }
  return uit;
}

std::vector<std::pair<const NtsBericht*, const NtsObject*>> NtsBerichten::Trajecten() const {
  std::vector<std::pair<const NtsBericht*, const NtsObject*>> uit;
  for (const auto& b : m_berichten)
    for (const auto& o : b.objecten)
      if (o.traject) uit.push_back({&b, &o});
  return uit;
}

// ---------------------------------------------------------------------------

int NtsDekking(const NtsBeperking& b, const wxDateTime& eerste, const wxDateTime& laatste,
               int vaar_van, int vaar_tot, NtsDicht* dicht) {
  if (dicht) *dicht = NtsDicht();
  if (!eerste.IsValid() || !laatste.IsValid()) return 0;
  int vv = std::max(0, std::min(1440, vaar_van)), vt = std::max(0, std::min(1440, vaar_tot));
  if (vt <= vv) {
    vv = 0;
    vt = 1440;
  }
  bool iets = false, alles = true;
  wxDateTime reeks_van;
  int reeks = 0;
  auto sluit = [&]() {
    if (dicht && reeks > dicht->dagen) {
      dicht->dagen = reeks;
      dicht->van = reeks_van;
      dicht->tot = reeks_van + wxDateSpan::Days(reeks - 1);
    }
    reeks = 0;
  };
  wxDateTime d = eerste.GetDateOnly();
  for (int n = 0; n < 400 && !d.IsLaterThan(laatste.GetDateOnly()); n++, d += wxDateSpan::Day()) {
    std::vector<bool> m(1440, false);
    for (const auto& p : b.perioden) Dek(p, d, &m);
    // alleen het vaarvenster telt
    int bezet = (int)std::count(m.begin() + vv, m.begin() + vt, true);
    if (bezet > 0) iets = true;
    if (bezet < vt - vv) {
      alles = false;
      sluit();
    } else {  // de hele vaardag dicht
      if (reeks == 0) reeks_van = d;
      reeks++;
    }
  }
  sluit();
  if (!iets) return 0;
  return alles ? 2 : 1;
}

wxString NtsWanneer(const NtsBeperking& b) {
  wxArrayString delen;
  for (const auto& p : b.perioden) {
    wxString t;
    bool doorlopend = p.interval == "CON" || (p.tijd_van < 0 && p.tijd_tot < 0);
    if (doorlopend) {
      wxString a = p.van.IsValid() ? Dag(p.van, p.tijd_van >= 0) : wxString();
      wxString z = p.tot.IsValid() ? Dag(p.tot, p.tijd_tot >= 0) : wxString();
      if (p.tijd_van >= 0 && !a.IsEmpty()) a += " " + Klok(p.tijd_van);
      if (p.tijd_tot >= 0 && !z.IsEmpty()) z += " " + Klok(p.tijd_tot);
      if (a.IsEmpty() && z.IsEmpty())
        t = "doorlopend";
      else if (z.IsEmpty())
        t = "vanaf " + a;
      else if (a.IsEmpty())
        t = "tot " + z;
      else if (a == z)
        t = a;
      else if (p.van.IsSameDate(p.tot) && p.tijd_van >= 0 && p.tijd_tot >= 0)  // zelfde dag
        t = Dag(p.van, true) + " " + Klok(p.tijd_van) + U("–") + Klok(p.tijd_tot);
      else
        t = a + U(" – ") + z;
    } else {
      wxString dagen;
      if (p.van.IsValid() && p.tot.IsValid())
        dagen = p.van.IsSameDate(p.tot) ? Dag(p.van, true) : Dag(p.van, false) + U(" – ") + Dag(p.tot, false);
      else if (p.van.IsValid())
        dagen = "vanaf " + Dag(p.van, false);
      wxString wanneer = "dagelijks";
      if (p.interval == "WRK") wanneer = "werkdagen";
      if (p.interval == "WKN") wanneer = "weekend";
      if (p.interval == "WRD") wanneer = "ma t/m za";
      if (p.interval == "NTI") wanneer = "'s nachts";
      static const char* D[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
      static const char* L[7] = {"zondag", "maandag", "dinsdag", "woensdag",
                                 "donderdag", "vrijdag", "zaterdag"};
      for (int i = 0; i < 7; i++)
        if (p.interval == D[i]) wanneer = L[i];
      if (p.van.IsValid() && p.tot.IsValid() && p.van.IsSameDate(p.tot)) wanneer.clear();
      wxString uren;
      if (p.tijd_van >= 0 || p.tijd_tot >= 0)
        uren = Klok(std::max(0, p.tijd_van)) + U("–") + Klok(p.tijd_tot < 0 ? 1440 : p.tijd_tot);
      t = dagen;
      if (!wanneer.IsEmpty()) t += (t.IsEmpty() ? "" : ", ") + wanneer;
      if (!uren.IsEmpty()) t += " " + uren;
    }
    if (delen.Index(t) == wxNOT_FOUND) delen.Add(t);
  }
  wxString uit;
  for (size_t i = 0; i < delen.size() && i < 3; i++) uit += (i ? U(" · ") : wxString()) + delen[i];
  if (delen.size() > 3) uit += wxString::Format(U(" · en nog %zu"), delen.size() - 3);
  return uit;
}
