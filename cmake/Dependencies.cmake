include(FetchContent)
if (POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
find_package(Git REQUIRED)
set(FETCHCONTENT_QUIET OFF)
set(_patch ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE})

# switch2-ble-con and BTstack are for personal, non-commercial use only. They
# are fetched here, never kept in this repository. Only their sources are used:
# SOURCE_SUBDIR names no directory, so their own CMake files do not run.
FetchContent_Declare(switch2con
  GIT_REPOSITORY https://github.com/dodgedoge-dev/switch2-ble-con.git
  GIT_TAG a663d5a
  GIT_CONFIG core.autocrlf=false
  SOURCE_SUBDIR none
  PATCH_COMMAND ${_patch} -DPATCH=${CMAKE_CURRENT_SOURCE_DIR}/patches/switch2-ble-con.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyPatch.cmake
)
FetchContent_Declare(btstack
  GIT_REPOSITORY https://github.com/bluekitchen/btstack.git
  GIT_TAG 330e195362752c93fde6b1d2a2310c8128d95369
  GIT_CONFIG core.autocrlf=false
  SOURCE_SUBDIR none
  PATCH_COMMAND ${_patch} -DPATCH=${CMAKE_CURRENT_SOURCE_DIR}/patches/btstack.patch
    -P ${CMAKE_CURRENT_LIST_DIR}/ApplyPatch.cmake
)

set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.4.22
  GIT_SHALLOW ON
)
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.93.1
  GIT_SHALLOW ON
  SOURCE_SUBDIR none
)
FetchContent_MakeAvailable(switch2con btstack json SDL3 imgui)

# --- switch2con: its C interface over BTstack --------------------------------
set(_bt ${btstack_SOURCE_DIR})
file(GLOB _bt_core ${_bt}/src/*.c)
file(GLOB _bt_ble ${_bt}/src/ble/*.c)
list(FILTER _bt_core EXCLUDE REGEX "btstack_(audio|lc3)")
list(FILTER _bt_ble EXCLUDE REGEX "le_device_db_memory")
if (WIN32)
  set(_bt_platform ${_bt}/platform/windows)
  set(_bt_platform_sources
    ${_bt_platform}/btstack_run_loop_windows.c
    ${_bt_platform}/btstack_tlv_windows.c
    ${_bt_platform}/hci_transport_h2_winusb.c)
  set(_bt_libs setupapi winusb bcrypt)
else()
  find_package(PkgConfig REQUIRED)
  find_package(Threads REQUIRED)
  pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
  set(_bt_platform ${_bt}/platform/posix)
  set(_bt_platform_sources
    ${_bt_platform}/btstack_run_loop_posix.c
    ${_bt_platform}/btstack_tlv_posix.c
    ${_bt}/platform/libusb/hci_transport_h2_libusb.c)
  set(_bt_libs PkgConfig::LIBUSB Threads::Threads)
endif()

# The two consoles share one BTstack: what is set here has to be the same for all
# that includes its headers.
add_library(btstack_headers INTERFACE)
target_include_directories(btstack_headers SYSTEM INTERFACE
  ${switch2con_SOURCE_DIR}/src/core  # btstack_config.h
  ${_bt}/src ${_bt}/chipset/realtek ${_bt}/chipset/zephyr ${_bt_platform}
  ${_bt}/3rd-party/micro-ecc ${_bt}/3rd-party/rijndael
  ${_bt}/3rd-party/bluedroid/encoder/include ${_bt}/3rd-party/bluedroid/decoder/include ${_bt}/3rd-party/yxml  # btstack.h asks for them
)
target_compile_definitions(btstack_headers INTERFACE HAVE_POSIX_FILE_IO ENABLE_CLASSIC)
if (WIN32)
  target_compile_definitions(btstack_headers INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_library(s2c STATIC
  ${_bt_core} ${_bt_ble} ${_bt_platform_sources}
  ${_bt}/src/classic/btstack_link_key_db_tlv.c
  ${_bt}/src/classic/device_id_server.c
  ${_bt}/src/classic/hid_device.c
  ${_bt}/src/classic/sdp_server.c
  ${_bt}/src/classic/sdp_util.c
  ${_bt}/3rd-party/micro-ecc/uECC.c
  ${_bt}/3rd-party/rijndael/rijndael.c
  ${_bt}/chipset/realtek/btstack_chipset_realtek.c
  ${switch2con_SOURCE_DIR}/src/core/btstack_ns2_runtime.cpp
  ${switch2con_SOURCE_DIR}/src/core/controller_input.cpp
  ${switch2con_SOURCE_DIR}/src/core/input_lease.cpp
  ${switch2con_SOURCE_DIR}/src/core/ns2_pro2_codec.cpp
  ${switch2con_SOURCE_DIR}/src/core/ns2_pro2_report.cpp
  ${switch2con_SOURCE_DIR}/src/core/switch2con_c_api.cpp
)
target_include_directories(s2c SYSTEM
  PUBLIC ${switch2con_SOURCE_DIR}/include
)
target_compile_definitions(s2c PRIVATE SWITCH2CON_HAS_BTSTACK=1)
if (WIN32)
  target_compile_definitions(s2c PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_link_libraries(s2c PUBLIC ${_bt_libs} PRIVATE btstack_headers nlohmann_json::nlohmann_json)
if (MSVC)
  target_compile_options(s2c PRIVATE /w /utf-8)
else()
  target_compile_options(s2c PRIVATE -w)
endif()

add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

# --- the adapter's firmware ---------------------------------------------------
# Linux has it in /lib/firmware; elsewhere the app looks beside itself.
option(SWITCHINE_FETCH_FIRMWARE "Download the Realtek firmware beside the app" ON)
function(switchine_firmware directory)
  set(_base https://gitlab.com/kernel-firmware/linux-firmware/-/raw/20260221)
  foreach(_file
      "rtl8761bu_fw|rtl_bt/rtl8761bu_fw.bin|1d7a9597349ad89344fa16c1913d3e39e9a12e966e417ca16871bc79bbe59edb"
      "rtl8761bu_config|rtl_bt/rtl8761bu_config.bin|6c28a3f07c6a30ed208c4b64862a23f02b7d93543ea980edd24df16bab45095f"
      "LICENCE.rtlwifi_firmware.txt|LICENCE.rtlwifi_firmware.txt|a61351665b4f264f6c631364f85b907d8f8f41f8b369533ef4021765f9f3b62e")
    string(REPLACE "|" ";" _parts ${_file})
    list(GET _parts 0 _name)
    list(GET _parts 1 _path)
    list(GET _parts 2 _hash)
    file(DOWNLOAD ${_base}/${_path} ${directory}/${_name} EXPECTED_HASH SHA256=${_hash})
  endforeach()
endfunction()
