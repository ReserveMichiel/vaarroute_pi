# Vaarroute – routeplanner voor de Nederlandse binnenwateren (OpenCPN-plugin)

Plugin voor [OpenCPN](https://opencpn.org) die bij een geplande reis laat zien welke
bruggen, sluizen, marifoonsectoren en stremmingen je onderweg tegenkomt, gefilterd op
je eigen schip (lengte, breedte, hoogte, diepgang) en je reisperiode.

**Hulpmiddel, geen navigatiemiddel.** Controleer altijd de officiële berichten.

## Status

Versie 0.1: het routepaneel met een voorbeeldreis (Piushaven Tilburg – Leiden).
De routeplanning zelf wordt stap voor stap vanuit de Python-versie overgezet.

## Installeren (Windows)

1. Ga naar **Actions** → de laatste geslaagde run → **Artifacts** en download het
   bestand dat bij jouw OpenCPN past (`x64` voor 64-bits, `Win32` voor 32-bits).
2. Pak de zip uit; daarin zit een `.tar.gz`.
3. OpenCPN → Opties → Plugins → **Importeer plugin…** → kies dat `.tar.gz`-bestand.
4. Zet de plugin aan en klik op het Vaarroute-icoon in de werkbalk.

## Het paneel

Van boven naar onder, altijd in vaarvolgorde:

- **Gepasseerde objecten** (ingeklapt)
- **Actueel**: marifoonsector waarin je vaart, en de eerstvolgende drie objecten
  met afstand en geschatte tijd
- **Rest van de route** (ingeklapt)
- **Actie nodig** en **Goed om te weten** (altijd zichtbaar)

Klik op een object om de objectkaart te openen en naar het object op de kaart te springen.
**Verberg vrije doorvaarten** laat alleen objecten zien waar je iets moet doen.

## Bronnen

Rijkswaterstaat – Fairway Information Services (FIS) en Notices to Skippers (NtS), CC0.

## Licentie

GPL v3 of later. Gebouwd op het ShipDriver-sjabloon van de OpenCPN-gemeenschap.
