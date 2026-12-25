# test-simple-clock: unit tests of the SimpleClock core (plain assert(), no framework).
# The program lives in a SIBLING repository (src-simple-clock); the documentation in another sibling
# (doc-simple-clock). Nothing is nested; override the paths with the cache variables.
#
#   cmake -S test-simple-clock -B build -G Ninja && cmake --build build && ctest --test-dir build
#
# Only core/ is built here (it needs no submodule, no Android, no Vulkan). The Android app itself
# (gui/, platform/android/, android/) is built with Gradle from src-simple-clock and has no desktop test.
cmake_minimum_required(VERSION 3.22)
project(simple_clock_tests LANGUAGES CXX)

set(SC_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src-simple-clock" CACHE PATH
    "Path of the SimpleClock repository (src-simple-clock)")
set(SC_DOC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../doc-simple-clock" CACHE PATH
    "Path of the SimpleClock documentation repository (doc-simple-clock)")

get_filename_component(SC_SRC_DIR "${SC_SRC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
get_filename_component(SC_DOC_DIR "${SC_DOC_DIR}" ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
if(NOT EXISTS "${SC_SRC_DIR}/CMakeLists.txt" OR NOT EXISTS "${SC_SRC_DIR}/core/CMakeLists.txt")
  message(FATAL_ERROR
    "test-simple-clock: the program (src-simple-clock) was not found at '${SC_SRC_DIR}'.\n"
    "Clone/place src-simple-clock next to test-simple-clock, or pass -DSC_SRC_DIR=/path/to/src-simple-clock.")
endif()
if(NOT EXISTS "${SC_DOC_DIR}/CLAUDE.md")
  message(STATUS "test-simple-clock: doc-simple-clock not found at '${SC_DOC_DIR}' (no test needs it).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The tests were Debug-only in the monolith (assert() must stay alive); here Debug is the default.
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# clock_core (pure C++17) as a subproject.
add_subdirectory("${SC_SRC_DIR}/core" "${CMAKE_CURRENT_BINARY_DIR}/clock_core")

enable_testing()
add_subdirectory(tests)
