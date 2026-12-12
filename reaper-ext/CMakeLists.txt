cmake_minimum_required(VERSION 3.20)

project(sprout_reaper_ext LANGUAGES CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 17)

include(cmake/FetchDependencies.cmake)

# Embed the shared Sprout workspace page so the extension DLL is self-contained.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/../ui/workspace.html"
  "${CMAKE_CURRENT_SOURCE_DIR}/../ui/sprout.css"
  "${CMAKE_CURRENT_SOURCE_DIR}/../ui/host.js"
  "${CMAKE_CURRENT_SOURCE_DIR}/../ui/components.js")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../ui/sprout.css" SPROUT_SHARED_CSS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../ui/host.js" SPROUT_SHARED_HOST_JS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../ui/components.js" SPROUT_SHARED_UI_JS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../ui/workspace.html" SPROUT_WORKSPACE_HTML)
string(REPLACE "/*__SPROUT_SHARED_CSS__*/" "${SPROUT_SHARED_CSS}"
  SPROUT_WORKSPACE_HTML "${SPROUT_WORKSPACE_HTML}")
string(REPLACE "/*__SPROUT_HOST_JS__*/" "${SPROUT_SHARED_HOST_JS}"
  SPROUT_WORKSPACE_HTML "${SPROUT_WORKSPACE_HTML}")
string(REPLACE "/*__SPROUT_UI_JS__*/" "${SPROUT_SHARED_UI_JS}"
  SPROUT_WORKSPACE_HTML "${SPROUT_WORKSPACE_HTML}")

# REAPER cannot read CSS. Generate the C++ track-colour mirror from the same
# tokens in ui/sprout.css so there is only one place to edit them.
function(sprout_palette_token token out_r out_g out_b)
  string(REGEX MATCH
    "${token}[ \t]*:[ \t]*#([0-9a-fA-F][0-9a-fA-F])([0-9a-fA-F][0-9a-fA-F])([0-9a-fA-F][0-9a-fA-F])"
    _match "${SPROUT_SHARED_CSS}")
  if(NOT _match)
    message(FATAL_ERROR "Sprout palette: missing ${token} in ui/sprout.css")
  endif()
  math(EXPR _r "0x${CMAKE_MATCH_1}" OUTPUT_FORMAT DECIMAL)
  math(EXPR _g "0x${CMAKE_MATCH_2}" OUTPUT_FORMAT DECIMAL)
  math(EXPR _b "0x${CMAKE_MATCH_3}" OUTPUT_FORMAT DECIMAL)
  set(${out_r} "${_r}" PARENT_SCOPE)
  set(${out_g} "${_g}" PARENT_SCOPE)
  set(${out_b} "${_b}" PARENT_SCOPE)
endfunction()

sprout_palette_token("--bank" SPROUT_BANK_R SPROUT_BANK_G SPROUT_BANK_B)
sprout_palette_token("--layer" SPROUT_LAYER_R SPROUT_LAYER_G SPROUT_LAYER_B)
sprout_palette_token("--event" SPROUT_EVENT_R SPROUT_EVENT_G SPROUT_EVENT_B)
sprout_palette_token("--dim-track" SPROUT_DIM_R SPROUT_DIM_G SPROUT_DIM_B)
get_filename_component(SPROUT_THEME_CSS_ABSOLUTE
  "${CMAKE_CURRENT_SOURCE_DIR}/../ui/sprout.css" ABSOLUTE)
file(TO_CMAKE_PATH "${SPROUT_THEME_CSS_ABSOLUTE}" SPROUT_THEME_CSS_PATH)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sprout_palette.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/sprout_palette.h"
  @ONLY)
string(LENGTH "${SPROUT_WORKSPACE_HTML}" SPROUT_WORKSPACE_LENGTH)
set(SPROUT_WORKSPACE_CHUNKS "")
set(SPROUT_WORKSPACE_OFFSET 0)
while(SPROUT_WORKSPACE_OFFSET LESS SPROUT_WORKSPACE_LENGTH)
  string(SUBSTRING "${SPROUT_WORKSPACE_HTML}" ${SPROUT_WORKSPACE_OFFSET} 6000
    SPROUT_WORKSPACE_CHUNK)
  string(APPEND SPROUT_WORKSPACE_CHUNKS
    "R\"SPROUT_CHUNK(${SPROUT_WORKSPACE_CHUNK})SPROUT_CHUNK\"\n")
  math(EXPR SPROUT_WORKSPACE_OFFSET "${SPROUT_WORKSPACE_OFFSET} + 6000")
endwhile()
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/workspace_assets.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/workspace_assets.h"
  @ONLY
)

# Copy the built extension into REAPER's per-user plug-ins folder. Leave the path
# empty to disable; CI does so automatically.
if(DEFINED ENV{CI})
  set(SPROUT_REAPER_USER_PLUGINS_DEFAULT "")
elseif(APPLE)
  set(SPROUT_REAPER_USER_PLUGINS_DEFAULT "$ENV{HOME}/Library/Application Support/REAPER/UserPlugins")
elseif(WIN32)
  file(TO_CMAKE_PATH "$ENV{APPDATA}/REAPER/UserPlugins" SPROUT_REAPER_USER_PLUGINS_DEFAULT)
else()
  set(SPROUT_REAPER_USER_PLUGINS_DEFAULT "")
endif()

set(SPROUT_REAPER_USER_PLUGINS "${SPROUT_REAPER_USER_PLUGINS_DEFAULT}" CACHE PATH
  "REAPER UserPlugins directory for the post-build install (empty disables)")

# CMake caches the first value, so a single `-DSPROUT_REAPER_USER_PLUGINS=` persists
# across later configures. Warn instead of quietly building an extension REAPER never
# loads. CI and unsupported platforms legitimately leave it empty.
if(NOT SPROUT_REAPER_USER_PLUGINS AND NOT DEFINED ENV{CI})
  if(SPROUT_REAPER_USER_PLUGINS_DEFAULT)
    message(WARNING
      "Sprout: SPROUT_REAPER_USER_PLUGINS is empty, so the extension will not be "
      "copied into REAPER's UserPlugins folder and will not appear in REAPER. "
      "Reconfigure with -DSPROUT_REAPER_USER_PLUGINS=\"${SPROUT_REAPER_USER_PLUGINS_DEFAULT}\" "
      "(or set it in CMakeCache.txt) to enable the post-build copy, or pass an "
      "explicit path for another REAPER install.")
  else()
    message(STATUS
      "Sprout: no automatic REAPER UserPlugins directory for this platform; "
      "install the built artifact by hand.")
  endif()
endif()

set(SPROUT_SOURCES
  src/entry.cpp
  src/ui.cpp
  src/capabilities.cpp
  src/reaper_api.cpp
  src/reaper_layout.cpp
  src/reaper_regions.cpp
  src/authoring.cpp
  src/sprout_palette.cpp
  src/export_reaper.cpp
  src/inspector.cpp
  src/menu_picker.cpp
  src/preview_session.cpp
  src/preview_session_json.cpp
  src/properties_ui.cpp
  src/runtime_parameters.cpp
  src/web_actions.cpp
)

# choc's WKWebView wrapper uses Objective-C runtime calls and `nil`.
if(APPLE)
  set_source_files_properties(src/ui.cpp PROPERTIES LANGUAGE OBJCXX)
endif()

add_library(sprout_model STATIC src/model/model.cpp)
target_compile_definitions(sprout_model PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(sprout_model SYSTEM PRIVATE
  "${REAPER_SDK_DIR}"
  "${WDL_SOURCE_DIR}/WDL"
)
target_include_directories(sprout_model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_library(sprout_metadata STATIC src/metadata/metadata.cpp)
target_include_directories(sprout_metadata PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_library(sprout_export STATIC src/export/wav.cpp src/export/plan.cpp src/export/manifest.cpp src/export/report.cpp src/export/staging.cpp src/export/gate.cpp)
target_include_directories(sprout_export PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(sprout_export PUBLIC sprout_model)

add_library(sprout_preview STATIC src/preview/provider.cpp src/preview/render.cpp)
target_include_directories(sprout_preview PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_library(sprout_layout STATIC src/layout/layout.cpp)
target_include_directories(sprout_layout PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(sprout_layout PUBLIC sprout_metadata)

add_library(sprout_providers STATIC src/providers/provider_catalog.cpp)
target_include_directories(sprout_providers PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(sprout_providers SYSTEM PRIVATE "${WDL_SOURCE_DIR}/WDL")
target_link_libraries(sprout_export PUBLIC sprout_metadata sprout_providers)

add_library(sprout_parameters STATIC src/parameters/targets.cpp)
target_include_directories(sprout_parameters PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(sprout_parameters PUBLIC sprout_layout sprout_providers)

enable_testing()
add_executable(sprout_model_tests tests/model_tests.cpp)
target_link_libraries(sprout_model_tests PRIVATE sprout_model)
target_compile_definitions(sprout_model_tests PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
  SPROUT_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../conformance/fixtures"
  SPROUT_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../schema/examples"
)
target_include_directories(sprout_model_tests SYSTEM PRIVATE "${WDL_SOURCE_DIR}/WDL")

add_test(NAME model COMMAND sprout_model_tests)

add_executable(sprout_metadata_tests tests/metadata_tests.cpp)
target_link_libraries(sprout_metadata_tests PRIVATE sprout_metadata)
add_test(NAME metadata COMMAND sprout_metadata_tests)

add_executable(sprout_export_tests tests/export_tests.cpp)
target_link_libraries(sprout_export_tests PRIVATE sprout_export sprout_model)
add_test(NAME export COMMAND sprout_export_tests)

add_executable(sprout_preview_tests tests/preview_tests.cpp)
target_link_libraries(sprout_preview_tests PRIVATE sprout_preview)
add_test(NAME preview COMMAND sprout_preview_tests)

add_executable(sprout_layout_tests tests/layout_tests.cpp)
target_link_libraries(sprout_layout_tests PRIVATE sprout_layout)
add_test(NAME layout COMMAND sprout_layout_tests)

add_executable(sprout_provider_catalog_tests tests/provider_catalog_tests.cpp)
target_link_libraries(sprout_provider_catalog_tests PRIVATE sprout_providers)
target_include_directories(sprout_provider_catalog_tests SYSTEM PRIVATE
  "${WDL_SOURCE_DIR}/WDL"
)
target_compile_definitions(sprout_provider_catalog_tests PRIVATE
  SPROUT_PROVIDER_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../schema/examples/providers"
  SPROUT_CAPABILITY_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../schema/examples/capabilities"
)
add_test(NAME provider_catalog COMMAND sprout_provider_catalog_tests)

add_executable(sprout_parameters_tests tests/parameters_targets_tests.cpp)
target_link_libraries(sprout_parameters_tests PRIVATE sprout_parameters)
add_test(NAME parameters COMMAND sprout_parameters_tests)

add_executable(sprout_preview_session_tests
  tests/preview_session_tests.cpp
  src/preview_session_json.cpp
)
target_link_libraries(sprout_preview_session_tests PRIVATE sprout_layout)
add_test(NAME preview_session COMMAND sprout_preview_session_tests)

if(APPLE)
  add_library(reaper_sprout MODULE
    ${SPROUT_SOURCES}
    "${WDL_SOURCE_DIR}/WDL/swell/swell-modstub.mm"
  )
  set_source_files_properties("${WDL_SOURCE_DIR}/WDL/swell/swell-modstub.mm"
    PROPERTIES COMPILE_OPTIONS "-w"
  )
  target_compile_definitions(reaper_sprout PRIVATE
    SWELL_PROVIDED_BY_APP=1
    NOMINMAX
  )
  target_include_directories(reaper_sprout SYSTEM PRIVATE
    "${REAPER_SDK_DIR}"
    "${CHOC_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${WDL_SOURCE_DIR}/WDL/swell"
    "${WDL_SOURCE_DIR}/WDL"
  )
  target_link_libraries(reaper_sprout PRIVATE
    sprout_model
    sprout_layout
    sprout_providers
    sprout_parameters
    sprout_export
    "-framework Cocoa"
    "-framework Foundation"
    "-framework WebKit"
  )
  set_target_properties(reaper_sprout PROPERTIES
    PREFIX ""
    SUFFIX ".dylib"
    OUTPUT_NAME "reaper_sprout"
  )
elseif(WIN32)
  add_library(reaper_sprout MODULE ${SPROUT_SOURCES})
  target_compile_definitions(reaper_sprout PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
  )
  target_include_directories(reaper_sprout SYSTEM PRIVATE
    "${REAPER_SDK_DIR}"
    "${CHOC_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
  )
  target_link_libraries(reaper_sprout PRIVATE sprout_model sprout_layout sprout_providers sprout_parameters sprout_export user32 gdi32 comctl32 shell32 ole32 oleaut32)
  set_target_properties(reaper_sprout PROPERTIES
    PREFIX ""
    SUFFIX ".dll"
    OUTPUT_NAME "reaper_sprout"
  )
else()
  message(FATAL_ERROR "The native extension targets Windows and macOS (plan.md §8.1).")
endif()

target_compile_options(reaper_sprout PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>
)

if(SPROUT_REAPER_USER_PLUGINS)
  message(STATUS
    "Sprout: post-build install enabled -> ${SPROUT_REAPER_USER_PLUGINS}")
  add_custom_command(TARGET reaper_sprout POST_BUILD
    COMMAND ${CMAKE_COMMAND}
      "-DSOURCE=$<TARGET_FILE:reaper_sprout>"
      "-DDEST=${SPROUT_REAPER_USER_PLUGINS}/$<TARGET_FILE_NAME:reaper_sprout>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InstallPlugin.cmake"
    COMMENT "Installing Sprout extension into REAPER UserPlugins"
    VERBATIM
  )
endif()
