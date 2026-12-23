# The Windows installer (.msi, needs WiX Toolset 3) and the portable .zip:
#   cpack -C Release -G "WIX;ZIP"

# Every licence that has to go with the program, in one file. It is also the
# licence page of the installer.
set(_notices ${CMAKE_BINARY_DIR}/LICENSES.txt)
file(WRITE ${_notices}
  "Switchine is unofficial: not made, approved or supported by Nintendo.\n"
  "It contains switch2-ble-con and BTstack, whose terms allow personal,\n"
  "non-commercial use only. The licences of everything it contains follow.\n")
foreach(_entry
    "switch2-ble-con|${switch2con_SOURCE_DIR}/LICENSE"
    "switch2-ble-con: third party notices|${switch2con_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    "BTstack|${btstack_SOURCE_DIR}/LICENSE"
    "SDL|${SDL3_SOURCE_DIR}/LICENSE.txt"
    "Dear ImGui|${imgui_SOURCE_DIR}/LICENSE.txt"
    "Roboto font, Copyright Google|${CMAKE_CURRENT_SOURCE_DIR}/licenses/Apache-2.0.txt"
    "nlohmann/json|${json_SOURCE_DIR}/LICENSE.MIT"
    "Realtek firmware|${CMAKE_BINARY_DIR}/firmware/LICENCE.rtlwifi_firmware.txt")
  string(REPLACE "|" ";" _parts "${_entry}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _file)
  file(READ ${_file} _text)
  file(APPEND ${_notices} "\n\n==== ${_name} ====\n\n${_text}")
endforeach()

install(TARGETS switchine RUNTIME DESTINATION .)
install(DIRECTORY ${CMAKE_BINARY_DIR}/firmware DESTINATION .)
install(FILES ${_notices} DESTINATION .)

set(CPACK_GENERATOR WIX ZIP)
set(CPACK_PACKAGE_NAME Switchine)
set(CPACK_PACKAGE_VENDOR "Fernando Glatz")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Play a docked Switch 2 in a window")
set(CPACK_PACKAGE_FILE_NAME switchine-${PROJECT_VERSION}-windows-x64)
set(CPACK_PACKAGE_INSTALL_DIRECTORY Switchine)
set(CPACK_PACKAGE_EXECUTABLES switchine Switchine)
set(CPACK_RESOURCE_FILE_LICENSE ${_notices})
set(CPACK_WIX_PROPERTY_ARPURLINFOABOUT https://github.com/fernandoglatz/switchine)
# Never change it: it is how a new version finds and replaces the old one.
set(CPACK_WIX_UPGRADE_GUID AD0714F7-D955-4121-9058-7D17D06CE777)
include(CPack)
