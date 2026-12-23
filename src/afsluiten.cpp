// Vaarroute plugin: het paneel veilig weghalen.
// License: GPLv3+
#include "afsluiten.h"

#include <wx/aui/aui.h>
#include <wx/window.h>

void VerwijderPaneel(wxAuiManager* aui, wxWindow* paneel) {
  if (!paneel) return;
  if (aui) aui->DetachPane(paneel);
  paneel->Hide();
  delete paneel;
}
