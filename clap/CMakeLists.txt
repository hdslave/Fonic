# SPDX-License-Identifier: MIT
#
# Fonic as a CLAP plug-in for the SP-16 (sp16plugins standard). One .clap file, one instrument.
#
#   Desktop:  cmake -S clap -B clap/build && cmake --build clap/build --config Release
#   The unit: cmake -S clap -B clap/build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake && cmake --build clap/build-unit
#   Its ZIP:  cmake --build clap/build-unit --target sp16-zip
#   Smoke test (desktop): ctest --test-dir clap/build -C Release
cmake_minimum_required(VERSION 3.16)
project(fonic_clap VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(cmake/sp16plugins.cmake)

set(FONIC_SOURCES src/entry.cpp src/plugin_base.cpp src/fonic.cpp src/presets.cpp src/canvas.cpp src/panel.cpp src/skin_preference.cpp)

# The .clap file's name may be stored by projects (SPEC 1.5): keep it in every release. 0.1.16 took the public name; the
# file was minitonic.clap before. The plug-in's id did not change.
sp16plugins_add_plugin(Fonic ${FONIC_SOURCES})
target_include_directories(Fonic PRIVATE ../Source src)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(Fonic PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(SP16PLUGINS_UNIT)
  # Leave the full symbol table out of the release: clap_entry is in the dynamic one.
  target_link_options(Fonic PRIVATE "LINKER:--strip-all")
  # The release ZIP (SPEC 2.5), named after the file and this project's version.
  add_custom_target(sp16-zip
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/package.sh" "$<TARGET_FILE:Fonic>"
            "${CMAKE_CURRENT_SOURCE_DIR}/release-docs" "${CMAKE_CURRENT_BINARY_DIR}/Fonic-${PROJECT_VERSION}-SP-16.zip"
    VERBATIM)
  add_dependencies(sp16-zip Fonic)
endif()

# Host-less smoke test: drives clap_entry the way a host does and checks sound, events, state and sleep.
enable_testing()
add_executable(fonic_smoke test/smoke.cpp ${FONIC_SOURCES})
target_include_directories(fonic_smoke SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_smoke PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
target_compile_definitions(fonic_smoke PRIVATE FONIC_VERSION="${PROJECT_VERSION}")
if(NOT WIN32)
  target_link_libraries(fonic_smoke PRIVATE m)
endif()
add_test(NAME fonic_smoke COMMAND fonic_smoke)

# Preview: paints the screen into a BMP for design checks without the unit.
add_executable(fonic_preview test/preview.cpp ${FONIC_SOURCES})
target_include_directories(fonic_preview SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_preview PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(fonic_preview PRIVATE m)
endif()

# pass-3 regression: refused screen-report pushes must not lose/unpair gestures
add_executable(fonic_pass3 test/pass3.cpp ${FONIC_SOURCES})
target_include_directories(fonic_pass3 SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_pass3 PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(fonic_pass3 PRIVATE m)
endif()
add_test(NAME fonic_pass3 COMMAND fonic_pass3)

# pass-3 regression: null arguments in any permitted call order must not crash
add_executable(fonic_nulltest test/nulltest.cpp ${FONIC_SOURCES})
target_include_directories(fonic_nulltest SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_nulltest PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(fonic_nulltest PRIVATE m)
endif()
add_test(NAME fonic_nulltest COMMAND fonic_nulltest)

# Snapped times and the shared DSP voice.
add_executable(fonic_snaptest test/snaptest.cpp ${FONIC_SOURCES})
target_include_directories(fonic_snaptest SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_snaptest PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(fonic_snaptest PRIVATE m)
endif()

add_test(NAME fonic_snaptest COMMAND fonic_snaptest)

# What the host and the player see: value text, preset names, the browser, gestures, the snap menu, the lit tab.
add_executable(fonic_host test/host.cpp ${FONIC_SOURCES})
target_include_directories(fonic_host SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(fonic_host PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(fonic_host PRIVATE m)
endif()
add_test(NAME fonic_host COMMAND fonic_host)

add_executable(fonic_voice test/voice.cpp)
target_include_directories(fonic_voice PRIVATE ../Source)
add_test(NAME fonic_voice COMMAND fonic_voice)

# Source-tree regression. Standalone CLAP exports may omit the source preset library.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Presets" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_presets.py")
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME fonic_preset_attacks
             COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test/preset_attacks.py")
    add_test(NAME fonic_flux_presets
             COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_flux.py" --check)
  endif()
endif()
