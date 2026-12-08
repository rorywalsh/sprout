cmake_minimum_required(VERSION 3.25)

project(SproutProviderSdk LANGUAGES C CXX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Keep provider libraries and harness executables together in the build tree so
# Windows can resolve the DLLs and macOS can resolve the dylibs during ctest.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(sprout_provider INTERFACE)
target_include_directories(sprout_provider INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(sprout_provider INTERFACE cxx_std_20)

if(MSVC)
  target_compile_options(sprout_provider INTERFACE /W4)
else()
  target_compile_options(sprout_provider INTERFACE -Wall -Wextra -pedantic)
endif()

option(SPROUT_PROVIDER_BUILD_EXAMPLES "Build the SDK example providers" ON)
option(SPROUT_PROVIDER_BUILD_TESTS "Build the SDK host harness" ON)

if(SPROUT_PROVIDER_BUILD_EXAMPLES)
  add_subdirectory(examples/gain-effect)
  add_subdirectory(examples/multi-filter)
  add_subdirectory(examples/donkey-source)
endif()

if(SPROUT_PROVIDER_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
