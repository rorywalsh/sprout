cmake_minimum_required(VERSION 3.25)

project(SproutPreview LANGUAGES C CXX VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
  if(WIN32)
    message(STATUS "CMAKE_MSVC_RUNTIME_LIBRARY not defined. Setting to static link")
  endif()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(APPLE)
  enable_language(OBJC)
  enable_language(OBJCXX)
  set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
  set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
  set(CMAKE_OBJCXX_FLAGS "${CMAKE_OBJCXX_FLAGS} -fobjc-arc")
  find_library(COCOA_LIBRARY Cocoa)
endif()

option(COPY_AFTER_BUILD "Install local copy after build" FALSE)
option(SPROUT_PREVIEW_BUILD_TESTS "Build the plugin runtime tests" ON)

# ---------------------------------------------------------------------------
# Lattice (CLAP-first plugin wrapper with a webview UI)
# ---------------------------------------------------------------------------
include(FetchContent)
set(LATTICE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LATTICE_ENABLE_ARA OFF CACHE BOOL "" FORCE)
set(FETCHCONTENT_UPDATES_DISCONNECTED_LATTICE ON)

FetchContent_Declare(
  lattice
  GIT_REPOSITORY https://github.com/rorywalsh/lattice.git
  GIT_TAG 0c4e016bc0d56066896e699b431f5271f40b9334
  # Notify the processor when the host closes the editor so the preview can stop.
  PATCH_COMMAND git apply --ignore-whitespace
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/lattice-editor-close.patch"
)
FetchContent_MakeAvailable(lattice)

# Lattice's helpers are defined inside its directory scope; re-include them for
# this project, as the AudioDesc example does.
set(LATTICE_ROOT_DIR "${lattice_SOURCE_DIR}")
include(${lattice_SOURCE_DIR}/cmake/lattice.cmake)

include_directories(
  ${lattice_SOURCE_DIR}/src
  ${LATTICE_INCLUDE_DIRS}
)

add_subdirectory(src)

if(SPROUT_PREVIEW_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
