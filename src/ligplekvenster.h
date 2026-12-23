// Vaarroute plugin: venster met één LVBHB-ligplek (beschrijving en details).
// License: GPLv3+
#pragma once

#include <functional>

#include <wx/wx.h>

#include "lvbhb.h"

class LigplekVenster : public wxDialog {
public:
  /// Toon de plek; maakt het venster als het er nog niet is (één tegelijk).
  /// diepgang: van het eigen schip (m), om te laten zien of het past.
  static void Toon(wxWindow* ouder, Lvbhb* lvbhb, long id, double diepgang, const wxString& schip,
                   std::function<void(int soort, const Ligplek&)> gebruik,
                   std::function<void(const Ligplek&)> bewaar);
  /// Na nieuwe details: het open venster bijwerken.
  static void WerkBij();
  /// Bij het afsluiten van de plugin.
  static void Sluit();

private:
  LigplekVenster(wxWindow* ouder);
  ~LigplekVenster() override;
  void Vul();
  void Onthoud();

  static LigplekVenster* s_open;
  Lvbhb* m_lvbhb = nullptr;
  long m_id = 0;
  double m_diepgang = 0;
  wxString m_schip;
  std::function<void(int, const Ligplek&)> m_gebruik;
  std::function<void(const Ligplek&)> m_bewaar;
  wxScrolledWindow* m_inhoud = nullptr;
};
