# SPDX-License-Identifier: MIT
#
# Minitonic as a CLAP plug-in for the SP-16 (sp16plugins standard). One .clap file, one instrument.
#
#   Desktop:  cmake -S clap -B clap/build && cmake --build clap/build --config Release
#   The unit: cmake -S clap -B clap/build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake && cmake --build clap/build-unit
#   Smoke test (desktop): ctest --test-dir clap/build -C Release
cmake_minimum_required(VERSION 3.16)
project(minitonic_clap VERSION 0.1.15 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(cmake/sp16plugins.cmake)

set(MINI_SOURCES src/entry.cpp src/plugin_base.cpp src/minitonic.cpp src/presets.cpp src/canvas.cpp src/panel.cpp)

# The .clap file's name is stored by projects (SPEC 1, Format and binary): keep it in every release.
sp16plugins_add_plugin(minitonic ${MINI_SOURCES})
target_include_directories(minitonic PRIVATE ../Source src)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(minitonic PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Host-less smoke test: drives clap_entry the way a host does and checks sound, events, state and sleep.
enable_testing()
add_executable(mini_smoke test/smoke.cpp ${MINI_SOURCES})
target_include_directories(mini_smoke SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(mini_smoke PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(mini_smoke PRIVATE m)
endif()
add_test(NAME mini_smoke COMMAND mini_smoke)

# Preview: paints the screen into a BMP for design checks without the unit.
add_executable(mini_preview test/preview.cpp ${MINI_SOURCES})
target_include_directories(mini_preview SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(mini_preview PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(mini_preview PRIVATE m)
endif()

# pass-3 regression: refused screen-report pushes must not lose/unpair gestures
add_executable(mini_pass3 test/pass3.cpp ${MINI_SOURCES})
target_include_directories(mini_pass3 SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(mini_pass3 PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(mini_pass3 PRIVATE m)
endif()
add_test(NAME mini_pass3 COMMAND mini_pass3)

# pass-3 regression: null arguments in any permitted call order must not crash
add_executable(mini_nulltest test/nulltest.cpp ${MINI_SOURCES})
target_include_directories(mini_nulltest SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(mini_nulltest PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(mini_nulltest PRIVATE m)
endif()
add_test(NAME mini_nulltest COMMAND mini_nulltest)

# Snapped times and the shared DSP voice.
add_executable(mini_snaptest test/snaptest.cpp ${MINI_SOURCES})
target_include_directories(mini_snaptest SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
target_include_directories(mini_snaptest PRIVATE "${SP16PLUGINS_INCLUDE_DIR}" ../Source src)
if(NOT WIN32)
  target_link_libraries(mini_snaptest PRIVATE m)
endif()

add_test(NAME mini_snaptest COMMAND mini_snaptest)

add_executable(mini_voice test/voice.cpp)
target_include_directories(mini_voice PRIVATE ../Source)
add_test(NAME mini_voice COMMAND mini_voice)

# Source-tree regression. Standalone CLAP exports may omit the source preset library.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Presets" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_presets.py")
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME mini_preset_attacks
             COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test/preset_attacks.py")
  endif()
endif()
