// Vaarroute plugin: gegevensmodel van een geplande reis.
// License: GPLv3+
#pragma once

#include <wx/string.h>
#include <wx/arrstr.h>
#include <utility>
#include <vector>

struct Object {
  double km = 0;
  wxString naam, soort, status;  // soort: brug/sluis; status: open/vrij/krap/onbekend/blokkeert
  double hoogte = -1;            // < 0: onbekend
  double breedte = -1;
  wxString type;                 // brug: "vast" of soort beweegbare brug (bijv. "draaibrug")
  double lat = 0, lon = 0;
  wxArrayString vhf;
  int laag = 0;  // 0 geen melding, 1 actie nodig, 2 goed om te weten
  wxString melding;
  wxArrayString wanneer;
  std::vector<std::pair<wxString, wxString>> kaart;  // objectkaart: label, waarde

  /// Object waarbij de schipper iets moet doen of opletten.
  bool VraagtAandacht() const {
    return status != "vrij" || soort == "sluis" || laag > 0;
  }
  wxString Samenvatting() const;
};

struct Sector {
  wxString naam, kanaal, post, telefoon;
  double van_km = 0, tot_km = 0;
};

struct Route {
  double km = 0;
  wxString status;
  wxArrayString redenen, vaarwegen;
  wxString vrij_vanaf;
  /// Route die niet past: km waar hij vastloopt (eerste object dat niet past), anders -1.
  double vast_km = -1;
  std::vector<Sector> marifoon;
  std::vector<Object> objecten;
  std::vector<std::pair<double, double>> lijn;  // lat, lon
  std::vector<double> lijn_km;                  // cumulatieve afstand per punt

  bool Mogelijk() const { return status == "mogelijk"; }
  /// Afstand langs de route (km) van het punt op de lijn dat het dichtst bij
  /// lat/lon ligt. afstand_lijn_km krijgt de afstand tot die lijn.
  double KmLangsRoute(double lat, double lon, double* afstand_lijn_km) const;
  /// Punt (lat, lon) op de lijn op afstand km langs de route.
  std::pair<double, double> PuntOpKm(double km) const;
  /// Het stuk lijn tussen twee afstanden langs de route (lat, lon).
  std::vector<std::pair<double, double>> Stuk(double van_km, double tot_km) const;
};

struct Reis {
  wxString naam, start, eind, gemaakt, schip;
  double kruissnelheid = 6.0;  // knopen, voor de vaartijdschatting
  std::vector<Route> routes;

  bool Laad(const wxString& pad, wxString* fout);
};

/// "1,25" (Nederlandse komma)
wxString Getal(double v, int decimalen = 1);
