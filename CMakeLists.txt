cmake_minimum_required(VERSION 3.22)
set(SWITCHINE_VERSION 0.1.0 CACHE STRING "Version; a release takes it from its tag")
project(switchine VERSION ${SWITCHINE_VERSION} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)  # MSVC defaults to an older one than BTstack needs
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if (APPLE)
  enable_language(OBJC)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")
endif()

# The C++ runtime inside the program: nothing else to install on Windows.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(cmake/Dependencies.cmake)

add_library(switchine_warnings INTERFACE)
if (MSVC)
  target_compile_options(switchine_warnings INTERFACE /W4 /utf-8)
  target_compile_definitions(switchine_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(switchine_warnings INTERFACE -Wall -Wextra)
endif()

add_library(switchine_core STATIC
  src/core/device_match.cpp
  src/core/input_pacer.cpp
  src/core/key_mouse.cpp
  src/core/mapping.cpp
  src/core/motion_fusion.cpp
  src/core/pro_controller.cpp
  src/core/rumble_gate.cpp
  src/core/settings.cpp
  src/core/shortcuts.cpp
  src/core/video_mode.cpp
  src/console/console_link.cpp
  src/console/firmware.cpp
)
target_include_directories(switchine_core PUBLIC src)
target_link_libraries(switchine_core PUBLIC s2c PRIVATE nlohmann_json::nlohmann_json switchine_warnings)

add_library(switchine_adapter STATIC
  $<IF:$<BOOL:${WIN32}>,src/console/adapter_windows.cpp,src/console/adapter_posix.cpp>
  src/console/s2c_backend.cpp
  src/console/switch1_backend.cpp
)
target_link_libraries(switchine_adapter PUBLIC switchine_core PRIVATE btstack_headers switchine_warnings nlohmann_json::nlohmann_json)

if (NOT SWITCHINE_CORE_ONLY)
include(cmake/Embed.cmake)
switchine_embed(${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf switchine_font ${CMAKE_BINARY_DIR}/font.cpp)
add_executable(switchine WIN32
  ${CMAKE_BINARY_DIR}/font.cpp
  src/app/audio.cpp src/app/config.cpp src/app/input.cpp src/app/main.cpp src/app/ui.cpp src/app/video.cpp
)
if (MSVC)
  target_sources(switchine PRIVATE packaging/windows/switchine.manifest)
elseif (WIN32)
  enable_language(RC)
  target_sources(switchine PRIVATE packaging/windows/switchine.rc)
  target_link_options(switchine PRIVATE -static)
endif()
if (UNIX AND NOT APPLE)
  install(TARGETS switchine RUNTIME DESTINATION bin)
  install(FILES packaging/linux/70-switchine.rules DESTINATION lib/udev/rules.d)
  install(FILES packaging/linux/io.github.fernandoglatz.switchine.desktop DESTINATION share/applications)
endif()
target_compile_definitions(switchine PRIVATE SWITCHINE_VERSION="${PROJECT_VERSION}")
target_link_libraries(switchine PRIVATE switchine_adapter imgui SDL3::SDL3 switchine_warnings)
if (APPLE)
  set_target_properties(switchine PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in
    MACOSX_BUNDLE_GUI_IDENTIFIER io.github.fernandoglatz.switchine
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
  )
endif()
if (SWITCHINE_FETCH_FIRMWARE)
  switchine_firmware(${CMAKE_BINARY_DIR}/firmware)
  add_custom_command(TARGET switchine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_BINARY_DIR}/firmware
      $<IF:$<PLATFORM_ID:Darwin>,$<TARGET_FILE_DIR:switchine>/../Resources/firmware,$<TARGET_FILE_DIR:switchine>/firmware>)
endif()

endif()

option(SWITCHINE_TESTS "Build the tests" ON)
if (SWITCHINE_TESTS)
  enable_testing()
  FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/releases/download/v2.4.12/doctest.h
    DOWNLOAD_NO_EXTRACT ON
  )
  FetchContent_MakeAvailable(doctest)
  add_executable(switchine_tests tests/main.cpp tests/test_core.cpp tests/test_key_mouse.cpp tests/test_pro_controller.cpp tests/test_console.cpp)
  target_include_directories(switchine_tests SYSTEM PRIVATE ${doctest_SOURCE_DIR})
  target_link_libraries(switchine_tests PRIVATE switchine_core switchine_warnings)
  add_test(NAME switchine_tests COMMAND switchine_tests)

  add_executable(switch1_link_test tests/main.cpp tests/test_switch1_link.cpp)
  target_include_directories(switch1_link_test SYSTEM PRIVATE ${doctest_SOURCE_DIR})
  target_link_libraries(switch1_link_test PRIVATE switchine_adapter btstack_headers switchine_warnings)
  add_test(NAME switch1_link_test COMMAND switch1_link_test)
  set_tests_properties(switch1_link_test PROPERTIES TIMEOUT 60)

  # Upstream's own tests, on the sources as patched here.
  foreach(_name ns2_pro2_codec ns2_pro2_report input_lease)
    add_executable(upstream_${_name} ${switch2con_SOURCE_DIR}/tests/test_${_name}.cpp)
    target_include_directories(upstream_${_name} SYSTEM PRIVATE ${switch2con_SOURCE_DIR}/src/core)
    target_link_libraries(upstream_${_name} PRIVATE s2c nlohmann_json::nlohmann_json)
    add_test(NAME upstream_${_name} COMMAND upstream_${_name})
  endforeach()
endif()

if (WIN32)
  include(cmake/WindowsPackage.cmake)
endif()
