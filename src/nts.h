// Vaarroute plugin: scheepvaartberichten (Notices to Skippers, NtS 4.0) van
// Rijkswaterstaat: stremmingen, geen bediening, oponthoud, beperkingen.
// License: GPLv3+
//
// De berichten komen van de NtS-dienst op vaarweginformatie.nl (SOAP, zonder
// aanmelden), worden bewaard als XML en hier gelezen. Een bericht noemt de
// ISRS-code van het object (sluis, brug, kolk) of een stuk vaarweg met een
// begin- en eindpunt; per object staan er beperkingen met tijdvakken in.
#pragma once

#include <map>
#include <vector>

#include <wx/arrstr.h>
#include <wx/datetime.h>
#include <wx/string.h>

/// Tijdvak van een beperking.
struct NtsPeriode {
  wxDateTime van, tot;            // datums (tot = laatste dag); ongeldig = open
  int tijd_van = -1, tijd_tot = -1;  // minuten na middernacht; -1 = hele dag
  wxString interval;              // DAY, CON, WRK, NTI, WKN, MON … SUN, leeg
};

struct NtsBeperking {
  wxString code;  // OBSTRU, NOSERV, DELAY, CLEHEI, …
  std::vector<NtsPeriode> perioden;
  double waarde = -1;  // < 0: geen
  wxString eenheid, indicatie, positie;
};

struct NtsPlek {
  double lat = 0, lon = 0;
};

struct NtsObject {
  wxArrayString isrs;  // ISRS-codes (20 tekens)
  wxString naam, soort, vaarweg;  // soort: LCK, BRI, LKB, FWY, …
  std::vector<NtsPlek> plekken;
  bool traject = false;  // stuk vaarweg (fairway_section)
  std::vector<NtsBeperking> beperkingen;
};

struct NtsBericht {
  wxString nummer;  // "2026/7920"
  int volgnummer = 0;
  wxString onderwerp, reden, inhoud, bron, telefoon;
  wxDateTime van, tot;  // geldigheid (datums)
  std::vector<NtsObject> objecten;
};

class NtsBerichten {
public:
  /// Alle pagina's (pagina.N.xml) in een map inlezen; false als er niets is.
  bool LeesMap(const wxString& map);
  /// Eén antwoord van de dienst toevoegen. Geeft het aantal berichten.
  int LeesXml(const wxString& xml);
  /// Ingetrokken berichten weg; per nummer alleen het laatste volgnummer.
  void Opschonen();

  const std::vector<NtsBericht>& Alle() const { return m_berichten; }
  /// (bericht, object) voor een ISRS-code.
  std::vector<std::pair<const NtsBericht*, const NtsObject*>> Voor(const wxString& isrs) const;
  /// Alle stukken vaarweg met een bericht.
  std::vector<std::pair<const NtsBericht*, const NtsObject*>> Trajecten() const;
  wxDateTime Datum() const { return m_datum; }
  void ZetDatum(const wxDateTime& t) { m_datum = t; }

private:
  void Index();
  std::vector<NtsBericht> m_berichten;
  std::multimap<wxString, std::pair<size_t, size_t>> m_isrs;  // code -> (bericht, object)
  wxDateTime m_datum;
};

/// Hoeveel van de reis (van eerste tot en met laatste dag) valt onder de
/// beperking: 0 = niets, 1 = een deel, 2 = de hele reis (ook 's nachts).
/// Langste reeks dagen waarop het hele vaarvenster dicht is.
struct NtsDicht {
  wxDateTime van, tot;
  int dagen = 0;
};
/// Alleen het vaarvenster (minuten na middernacht) telt; 's nachts dicht is geen bezwaar.
int NtsDekking(const NtsBeperking& b, const wxDateTime& eerste, const wxDateTime& laatste,
               int vaar_van = 0, int vaar_tot = 1440, NtsDicht* dicht = nullptr);

/// "wo 24 dec 07:00 – do 25 dec 16:00", "15 – 19 feb, dagelijks 20:00–06:00".
wxString NtsWanneer(const NtsBeperking& b);
