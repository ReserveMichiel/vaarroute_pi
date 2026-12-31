// Vaarroute plugin: vaarwegnetwerk en routeplanner (overgezet uit router.py).
// License: GPLv3+
//
// Graaf: knopen = vaarwegjuncties, kanten = vaarwegvakken. Per vak wordt met de
// scheepsmaten bekeken of het passeerbaar is (bruggen/openingen, sluiskolken,
// maximale afmetingen). De planner geeft tot drie verschillende routes.
#pragma once

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include <wx/arrstr.h>
#include <wx/datetime.h>
#include <wx/string.h>

#include "nts.h"
#include "reis.h"

struct LL {
  double lon = 0, lat = 0;
};

struct Schip {
  wxString naam = "ReserveV";
  double lengte = 23.0, breedte = 4.25, hoogte = 5.30, diepgang = 1.10;
  /// Hoogte met alles gestreken (mast, tent, bimini); 0 = niet te strijken.
  double kruiphoogte = 3.25;
  double marge_hoogte = 0.10, marge_breedte = 0.20;
  double kruissnelheid = 6.0;  // knopen
  /// Vaarvenster: tussen deze tijden wordt gevaren (minuten na middernacht).
  /// Wat alleen daarbuiten dicht is, telt niet mee.
  int vaar_van = 8 * 60, vaar_tot = 20 * 60;

  /// De laagste hoogte die het schip kan aannemen: daarmee wordt gerekend.
  double Laagst() const { return kruiphoogte > 0 ? std::min(kruiphoogte, hoogte) : hoogte; }
  bool KanStrijken() const { return Laagst() < hoogte; }
};

/// Bedieningsregime uit de FIS-dataservice (operatingtimes).
struct Bedienregel {
  int van = 0, tot = 0;  // minuten na middernacht
  unsigned dagen = 0;    // bit 0 = maandag ... bit 6 = zondag
  bool feestdag = false;
  wxString code;  // Recommendation, bijv. GEEN, VERZ
};
struct Bedienperiode {
  wxString start, eind, note;  // MMDD
  std::vector<Bedienregel> regels;
};
struct Regime {
  wxString naam, note;
  int aanmelden = 0;  // aanmeldtermijn in uren (SignInPeriod)
  std::vector<Bedienperiode> perioden;
};

struct Vak {
  long id = 0, fairway = 0, start = 0, eind = 0, routeid = 0;
  double kmb = 0, kme = 0, km = 0;
  std::vector<LL> lijn;
  wxString cemt;       // CEMT-klasse (alleen uit EuRIS)
  bool euris = false;  // buitenland, uit EuRIS
  bool zonder_objecten = false;  // EuRIS kent hier geen bruggen of sluizen (bijv. Wallonië)
};

/// Ids van EuRIS-objecten liggen hierboven (zie tools/euris_omzetten.py).
const long EURIS_ID0 = 1500000000L;

struct Opening {
  long id = 0, parent = 0, vak = 0, isrs = 0;
  wxString naam, type, parenttype, note;
  double hoogte = -1, breedte = -1;  // < 0: onbekend
  LL xy;
};

struct Kunstwerk {  // brug of sluis
  long id = 0, vak = 0, isrs = 0, bediening = 0;
  wxString naam, telefoon, plaats, note;
  double km = 0;
  bool op_afstand = false;
  LL xy;
};

struct Kolk {
  long id = 0, parent = 0, vak = 0, isrs = 0;
  wxString naam;
  double lengte = -1, breedte = -1, deurbreedte = -1;
};

struct MaxAfmeting {
  long routeid = 0;
  double kmb = 0, kme = 0, lengte = -1, breedte = -1, hoogte = -1, diepgang = -1;
};

struct Sectorvlak {
  wxString naam, kanaal, post, telefoon;
  std::vector<std::vector<std::vector<LL>>> polygonen;  // polygoon -> ringen -> punten
  double minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
};

/// Een brug, sluis of trajectbeperking op een vak, beoordeeld voor een schip.
struct Punt {
  enum Soort { BRUG, SLUIS, TRAJECT } soort = BRUG;
  enum Status { VRIJ, MOET_OPEN, KRAP, ONBEKEND, BLOKKEERT, KRUIP } status = VRIJ;
  bool krap = false;  // bij KRUIP: ook op kruiphoogte krap
  wxString naam, reden, type;
  double hoogte = -1, breedte = -1;
  long vak = 0, isrs = 0;
  LL xy;
  const Kunstwerk* object = nullptr;
  std::vector<const Kolk*> kolken;
  std::vector<const Opening*> openingen;
};

/// Gevonden route (alleen fysiek, nog zonder stremmingen).
struct Gevonden {
  std::vector<long> vakken;
  std::vector<LL> lijn;
  std::vector<std::pair<Punt, double>> punten;  // punt + afstand langs de route (km)
  double km = 0;
  bool passeerbaar = true;
};

class Netwerk {
public:
  /// Lees alles uit de map met FIS-bestanden. Geeft false bij een fout.
  /// Vaarweggegevens inlezen; 'extra' is een tweede map (EuRIS: België, Duitsland,
  /// Frankrijk) die aan de grens op het eerste net wordt aangesloten.
  bool Laad(const wxString& map, wxString* fout, const wxString& extra = wxString());
  bool Geladen() const { return !m_vak.empty(); }
  size_t AantalVakken() const { return m_vak.size(); }
  size_t AantalRegimes() const { return m_regimes.size(); }

  /// Tot n verschillende routes. via: tussenpunten; via_vaarweg: namen.
  /// blok: vakken die door een scheepvaartbericht de hele reisperiode dicht
  /// zijn, met de punten die dat uitleggen.
  std::vector<Gevonden> Routes(const LL& van, const LL& naar, const Schip& s,
                               const std::vector<LL>& via, const wxArrayString& via_vaarweg,
                               int n = 3, bool filter = true,
                               const std::map<long, std::vector<Punt>>* blok = nullptr,
                               const wxDateTime* eerste = nullptr,
                               const wxDateTime* laatste = nullptr) const;

  /// Scheepvaartberichten die bij het plannen worden meegenomen (of geen).
  /// Hoeveel grensaansluitingen er tussen de twee netten zijn gemaakt.
  int Grensaansluitingen() const { return m_grens; }
  void ZetBerichten(const NtsBerichten* nts) { m_nts = nts; }
  /// ISRS-code van een object (id uit FIS), of leeg.
  wxString IsrsCode(long isrs) const;

  /// Volledige planning als Reis (zoals de plugin hem toont).
  Reis Plan(const LL& van, const LL& naar, const Schip& s, const std::vector<LL>& via,
            const wxArrayString& via_vaarweg, const wxString& start, const wxString& eind) const;

  /// Namen van alle vaarwegen (voor aanvullen bij 'via').
  wxArrayString Vaarwegnamen() const;
  /// Dichtstbijzijnde knoop die in het netwerk zit, met afstand (km).
  long Snap(const LL& p, double* afstand = nullptr) const;
  wxString Vaarwegnaam(long vak) const;

private:
  void Beoordeel(const Vak& v, const Schip& s, bool* ok, std::vector<Punt>* punten) const;
  std::vector<std::pair<long, long>> Dijkstra(long a, long b, const std::set<long>& toegestaan,
                                              const std::unordered_map<long, double>& straf,
                                              const std::unordered_map<long, double>& extra) const;
  std::unordered_map<long, double> Afstanden(long a, const std::set<long>& toegestaan) const;
  std::set<long> VaarwegVakken(const wxString& naam) const;
  long ViaKnoop(long a, const wxString& naam, const std::set<long>& toegestaan) const;
  /// Vakken die een bericht de hele periode dichtzet (stremming, te laag, …).
  std::map<long, std::vector<Punt>> NtsBlokkades(const Schip& s, const wxDateTime& eerste,
                                                 const wxDateTime& laatste) const;
  /// Berichten bij één object van de route zetten.
  void NtsBijObject(const Punt& p, Object* o, Route* r, const Schip& s, const wxDateTime& eerste,
                    const wxDateTime& laatste) const;
  /// Berichten over stukken vaarweg langs de route als eigen regels toevoegen.
  void NtsTrajecten(Route* r, const Schip& s, const wxDateTime& eerste,
                    const wxDateTime& laatste) const;
  std::vector<Sector> SectorenLangs(const std::vector<LL>& lijn) const;
  void ObjectKaart(const Punt& p, Object* o) const;
  void Bediening(const Punt& p, const wxString& start, const wxString& eind, const Schip& s,
                 Object* o) const;
  /// Bediening van een object in de reisperiode, binnen het vaarvenster.
  struct BedienDag {
    wxDateTime d;
    wxString tekst;
    int periode;
    bool feest, open;
  };
  struct BedienStand {
    bool gevonden = false;
    std::vector<BedienDag> dagen;
    int geen = 0;               // dagen zonder bediening binnen het vaarvenster
    wxDateTime dicht_van, dicht_tot;  // langste reeks dichte dagen (niet alleen weekend)
    int dicht_dagen = 0;
    std::set<wxString> codes;
    wxString notes, tel;
    bool sterk = false, vraagt = false, aanvragen = false, buiten = false, geen_tijden = false;
    bool regime_note = false;
    /// Nergens in de periode bediend en ook niet aan te vragen: dicht.
    bool Dicht() const;
  };
  BedienStand Bedienstand(const Punt& p, const wxDateTime& a, const wxDateTime& b,
                          const Schip& s) const;
  /// Bedientijden op één dag: leeg = geen bediening; false = regime onbekend.
  bool OpDag(const Regime& r, const wxDateTime& dag, std::vector<Bedienregel>* tijden,
             wxString* periode_note, int* periode = nullptr) const;

  std::unordered_map<long, Vak> m_vak;
  std::unordered_map<long, std::vector<std::pair<long, long>>> m_adj;  // knoop -> (buur, vak)
  std::unordered_map<long, LL> m_knoop;
  std::unordered_map<long, std::map<long, Kunstwerk>> m_bruggen;  // vak -> id -> brug
  std::unordered_map<long, std::map<std::pair<wxString, long>, std::vector<Opening>>> m_openingen;
  std::unordered_map<long, std::map<long, Kunstwerk>> m_sluizen;
  std::unordered_map<long, std::vector<Kolk>> m_kolken;
  std::unordered_map<long, std::vector<MaxAfmeting>> m_maxdim;  // routeid
  std::unordered_map<long, wxString> m_vaarwegen;               // fairwayid -> naam
  std::unordered_map<long, wxArrayString> m_vhf;                // parentid -> kanalen
  std::vector<Sectorvlak> m_sectoren;
  std::unordered_map<long, Regime> m_regimes;  // operatingtimesid -> regime
  std::unordered_map<long, wxString> m_isrs_code;  // isrs-id -> ISRS-code
  /// ISRS-code -> (vak, soort: 0 brug, 1 opening, 2 sluis, 3 kolk)
  struct CodeVak {
    long vak;
    int soort;  // 0 brug, 1 opening, 2 sluis, 3 kolk
    long isrs;
  };
  std::multimap<wxString, CodeVak> m_code_vak;
  int m_grens = 0;
  /// Brug waarvan we de hoogte niet weten en die ook niet op een vaarweg van
  /// spitsmaat of groter ligt: rode vlag.
  bool HoogteOnzeker(const Punt& p) const;
  /// CEMT-klasse van het vak, als die minstens spitsmaat (klasse I) is; anders leeg.
  wxString Spitsklasse(long vak) const;
  void SluitGrenzenAan();
  const NtsBerichten* m_nts = nullptr;
};

double Haversine(const LL& a, const LL& b);
