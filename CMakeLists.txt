cmake_minimum_required(VERSION 3.20)
project(WTviewer VERSION 2.1.0 LANGUAGES CXX RC)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "WTviewer requires 64-bit Windows")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
if(MSVC)
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/EHsc;/MP>"
                      "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:/O1;/Gy;/Gw>")
  add_link_options("$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>")
endif()
option(CMAKE_UNITY_BUILD "Compile related sources together" ON)
configure_file(src/version.h.in generated/version.h @ONLY)
add_library(telemetry STATIC
  src/core.cpp src/propulsion.cpp src/wiki.cpp src/wep.cpp src/cooling.cpp
  src/layout.cpp src/profiles.cpp src/codec.cpp src/recording.cpp
  src/timeline.cpp src/replay_store.cpp src/log_reader.cpp src/csv.cpp src/example.cpp
  src/live.cpp src/client.cpp src/session.cpp src/storage.cpp)
target_include_directories(telemetry PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(telemetry PUBLIC src)
target_include_directories(telemetry SYSTEM PUBLIC third_party)
target_link_libraries(telemetry PUBLIC winhttp)

add_library(viewer_ui OBJECT src/app.cpp src/draw.cpp src/ui.cpp src/hud.cpp src/settings.cpp src/picker.cpp)
target_link_libraries(viewer_ui PUBLIC telemetry gdiplus dwmapi shell32 ole32 uuid)

add_executable(WTviewer WIN32 src/viewer.rc)
target_include_directories(WTviewer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(WTviewer PRIVATE viewer_ui)
set(WTVIEWER_OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "Destination for the viewer executable")
set_target_properties(WTviewer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${WTVIEWER_OUTPUT}>")
include(CTest)
if(BUILD_TESTING)
  add_executable(checks tests/checks.cpp)
  target_link_libraries(checks PRIVATE telemetry)
  add_test(NAME regression COMMAND checks)
  add_executable(ui_checks tests/ui_checks.cpp)
  target_link_libraries(ui_checks PRIVATE viewer_ui)
  add_test(NAME hud_and_settings COMMAND ui_checks)
endif()

# Stage only redistributable files. Keep recordings and preferences local.
set(PORTABLE "${CMAKE_CURRENT_BINARY_DIR}/portable")
add_custom_target(portable
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${PORTABLE}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:WTviewer>" "${PORTABLE}/WTviewer.exe"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${PORTABLE}/README.md"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.MIT" "${PORTABLE}/LICENSE.MIT"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${PORTABLE}" "${CMAKE_COMMAND}" -E tar cf
        "${CMAKE_CURRENT_SOURCE_DIR}/WTviewer-x64.zip" --format=zip
        WTviewer.exe README.md LICENSE.MIT
    COMMAND "${CMAKE_COMMAND}" "-DARCHIVE=${CMAKE_CURRENT_SOURCE_DIR}/WTviewer-x64.zip"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/checksum.cmake"
    DEPENDS WTviewer
    VERBATIM
)
