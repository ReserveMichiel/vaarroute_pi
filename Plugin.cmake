# ~~~
# Summary:      Vaarroute plugin setup (based on the ShipDriver template)
# License:      GPLv3+
# ~~~

set(OCPN_TEST_REPO "opencpn/vaarroute-alpha" CACHE STRING "Default repository for untagged builds")
set(OCPN_BETA_REPO "opencpn/vaarroute-beta" CACHE STRING "Default repository for tagged beta builds")
set(OCPN_RELEASE_REPO "opencpn/vaarroute-prod" CACHE STRING "Default repository for tagged builds")

set(PKG_NAME vaarroute_pi)
set(PKG_VERSION 0.9.0) # Major.Minor.Patch
set(PKG_PRERELEASE "")

set(DISPLAY_NAME Vaarroute)     # Dialogs, installer artifacts, ...
set(PLUGIN_API_NAME Vaarroute)  # As of GetCommonName() in plugin API
set(PKG_SUMMARY "Routeplanner voor de Nederlandse binnenwateren")
set(PKG_DESCRIPTION [=[
Routeplanner voor de Nederlandse binnenwateren. Toont bruggen, sluizen,
marifoonsectoren en stremmingen langs de route, gefilterd op het eigen schip
en de reisperiode. Hulpmiddel, geen navigatiemiddel.
Gegevens: Rijkswaterstaat (FIS, NtS), CC0.
]=])

set(PKG_AUTHOR "Michiel")
set(PKG_IS_OPEN_SOURCE "yes")
set(PKG_HOMEPAGE https://github.com/ReserveMichiel/vaarroute_pi)
set(PKG_INFO_URL https://github.com/ReserveMichiel/vaarroute_pi)

set(SRC
    src/vaarroute_pi.h
    src/vaarroute_pi.cpp
    src/reis.h
    src/reis.cpp
    src/routepaneel.h
    src/routepaneel.cpp
    src/icoon.h
    src/icoon.cpp
    src/gegevens.h
    src/gegevens.cpp
    src/plekken.h
    src/plekken.cpp
    src/reizen.h
    src/reizen.cpp
    src/ui.h
    src/ui.cpp
    src/afsluiten.h
    src/afsluiten.cpp
    src/lvbhb.h
    src/lvbhb.cpp
    src/ligplekvenster.h
    src/ligplekvenster.cpp
    src/netwerk.h
    src/netwerk.cpp
    src/nts.h
    src/nts.cpp
    src/nts_ophalen.h
    src/nts_ophalen.cpp
    src/euris.h
    src/euris.cpp
)

set(PKG_API_LIB api-18)  # OpenCPN 5.8 en nieuwer

macro(late_init)
  # OpenCPN-symbolen die de plugin gebruikt (zoals wxEVT_DOWNLOAD_EVENT)
  # worden dan als dllimport gedeclareerd.
  target_compile_definitions(${PACKAGE_NAME} PRIVATE MAKING_PLUGIN)
  if (MSVC)
    target_compile_options(${PACKAGE_NAME} PRIVATE /utf-8)
  endif ()
endmacro ()

macro(add_plugin_libraries)
  add_subdirectory("${CMAKE_SOURCE_DIR}/opencpn-libs/wxJSON")
  target_link_libraries(${PACKAGE_NAME} ocpn::wxjson)

  add_subdirectory("${CMAKE_SOURCE_DIR}/opencpn-libs/plugin_dc")
  target_link_libraries(${PACKAGE_NAME} ocpn::plugin-dc)

  if (WIN32)
    target_link_libraries(${PACKAGE_NAME} winhttp)  # scheepvaartberichten ophalen
  endif ()
endmacro ()
