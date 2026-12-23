// Vaarroute plugin: het paneel veilig weghalen bij het uitschakelen of vervangen.
// License: GPLv3+
#pragma once

class wxAuiManager;
class wxWindow;

/// Paneel uit de AUI-indeling halen en meteen weggooien.
///
/// Bewust GEEN aui->Update(): dat tekent het kaartvenster direct opnieuw, en
/// bij het vervangen van de plugin (Opties → Plugins, OpenGL aan) liet dat
/// OpenCPN 5.14.2 crashen in de grafische driver (crash 23-12-2026, 0.6.2).
/// OpenCPN werkt de indeling zelf bij als de plugin is uitgeschakeld.
/// Ook geen Destroy(): weggooien moet nú, niet pas als het programma weer
/// rustig is, want daarna kan de plugin-DLL al uit het geheugen zijn.
void VerwijderPaneel(wxAuiManager* aui, wxWindow* paneel);
