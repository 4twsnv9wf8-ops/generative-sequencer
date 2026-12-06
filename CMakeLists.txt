cmake_minimum_required(VERSION 3.20)
project(genseq CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(GENSEQ_WERROR "Treat warnings as errors" ON)
set(GENSEQ_FLAGS -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti)
if(GENSEQ_WERROR)
  list(APPEND GENSEQ_FLAGS -Werror)
endif()

add_library(genseq
  core/src/time.cpp
  core/src/pitch.cpp
  core/src/harmony.cpp
  core/src/counterpoint.cpp
  core/src/modulation.cpp
  core/src/pattern.cpp
  core/src/engines.cpp
  core/src/variation.cpp
  core/src/phrase.cpp
  core/src/notation.cpp
  core/src/harmonize.cpp
  core/src/ostinato.cpp
  core/src/keymotion.cpp
  core/src/vocabulary.cpp
  core/src/midi.cpp
  core/src/host.cpp
  core/src/live_scene.cpp
  core/src/engine.cpp
  core/src/ornament.cpp
  core/src/motif.cpp
  core/src/markov.cpp
  core/src/json.cpp
  core/src/scene.cpp)
target_include_directories(genseq PUBLIC core/include)
target_compile_options(genseq PRIVATE ${GENSEQ_FLAGS})

add_executable(genseq-render tools/genseq-render/main.cpp)
target_link_libraries(genseq-render PRIVATE genseq)
target_compile_options(genseq-render PRIVATE ${GENSEQ_FLAGS})

enable_testing()
file(GLOB GENSEQ_TEST_SOURCES tests/unit/*.cpp)
add_executable(genseq-tests ${GENSEQ_TEST_SOURCES})
target_link_libraries(genseq-tests PRIVATE genseq)
target_compile_options(genseq-tests PRIVATE ${GENSEQ_FLAGS})
target_compile_definitions(genseq-tests PRIVATE GENSEQ_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME genseq-tests COMMAND genseq-tests)
