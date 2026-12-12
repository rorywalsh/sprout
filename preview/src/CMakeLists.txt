set(PLUGIN_NAME SproutPreview)
# Display name only. The target, bundle and CLAP id stay stable so existing
# projects, plugin state and installed files keep resolving.
set(PLUGIN_DISPLAY_NAME "Sprout Player")
set(CLAP_WRAPPER_OUTPUT_NAME ${PLUGIN_NAME})
set(LATTICE_ROOT_DIR "${lattice_SOURCE_DIR}")

add_library(sprout_preview_core STATIC
  AudioFile.cpp
  AudioFile.h
  Engine.cpp
  Engine.h
  Wav.cpp
  Wav.h
  audio/Fx.cpp
  audio/Fx.h
  audio/StandardFx.cpp
  audio/StandardFx.h
  provider/ProviderRegistry.cpp
  provider/ProviderRegistry.h
  provider/Sha256.cpp
  provider/Sha256.h
  provider/SharedLibrary.cpp
  provider/SharedLibrary.h
  third_party/stb_vorbis.c
)
target_include_directories(sprout_preview_core PUBLIC
  ${LATTICE_INCLUDE_DIRS}
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include
)
if(NOT WIN32)
  target_link_libraries(sprout_preview_core PUBLIC ${CMAKE_DL_LIBS})
endif()
target_compile_features(sprout_preview_core PUBLIC cxx_std_20)
if(TARGET nlohmann_json::nlohmann_json)
  target_link_libraries(sprout_preview_core PUBLIC nlohmann_json::nlohmann_json)
elseif(TARGET nlohmann_json)
  target_link_libraries(sprout_preview_core PUBLIC nlohmann_json)
endif()

set(SOURCE_FILES
  SproutPreviewProcessor.cpp
  SproutPreviewProcessor.h
  ${LATTICE_SOURCE_FILES}
)

add_library(${PLUGIN_NAME}-impl STATIC ${SOURCE_FILES})
# clap/clap-helpers are header-only interface targets. Link them on every
# platform so the CLAP include directories propagate; Lattice's own examples
# only inherit them from its parent-scope include_directories.
target_link_libraries(${PLUGIN_NAME}-impl PUBLIC sprout_preview_core clap clap-helpers)

set(PLUGIN_FEATURES
  CLAP_PLUGIN_FEATURE_AUDIO_EFFECT
  CLAP_PLUGIN_FEATURE_UTILITY
  CLAP_PLUGIN_FEATURE_STEREO
)

generate_plugin_header(${PLUGIN_NAME}-impl
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  UNIQUE_ID "com.sprout.preview"
  NAME "${PLUGIN_DISPLAY_NAME}"
  VENDOR "Sprout"
  URL "https://github.com/rorywalsh/sprout"
  MANUAL_URL "https://github.com/rorywalsh/sprout"
  SUPPORT_URL "https://github.com/rorywalsh/sprout"
  VERSION "0.1.0"
  DESCRIPTION "Sprout bank preview and audition plugin"
  FEATURES
    ${PLUGIN_FEATURES}
)

target_include_directories(${PLUGIN_NAME}-impl PRIVATE
  ${LATTICE_INCLUDE_DIRS}
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(${PLUGIN_NAME}-impl PRIVATE
  PRODUCT_NAME="${PLUGIN_DISPLAY_NAME}"
)

if(WIN32)
  target_compile_definitions(${PLUGIN_NAME}-impl PRIVATE _CRT_SECURE_NO_WARNINGS)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded" CACHE STRING "Multithreaded")
else()
  target_compile_options(${PLUGIN_NAME}-impl PRIVATE -Wall -Wextra -pedantic)
endif()

if(APPLE)
  target_link_libraries(${PLUGIN_NAME}-impl PUBLIC ${COCOA_LIBRARY})
endif()

make_clapfirst_plugins(
  TARGET_NAME ${PLUGIN_NAME}
  IMPL_TARGET ${PLUGIN_NAME}-impl
  OUTPUT_NAME "${PLUGIN_NAME}"
  ENTRY_SOURCE ${LATTICE_ROOT_DIR}/src/lattice/clap/Factory.cpp
  BUNDLE_IDENTIFIER "org.sprout.${PLUGIN_NAME}"
  BUNDLE_VERSION "0.1.0"
  COPY_AFTER_BUILD ${COPY_AFTER_BUILD}
  PLUGIN_FORMATS CLAP VST3 AUV2
  ASSET_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PLUGIN_NAME}_assets
)

set(RESOURCE_DIR_STANDALONE "${CMAKE_BINARY_DIR}/${PLUGIN_NAME}_assets/standalone_unused")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/player.html"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/sprout.css"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/host.js"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/components.js")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/sprout.css" SPROUT_SHARED_CSS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/host.js" SPROUT_SHARED_HOST_JS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/components.js" SPROUT_SHARED_UI_JS)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../ui/player.html" SPROUT_PREVIEW_HTML)
string(REPLACE "/*__SPROUT_SHARED_CSS__*/" "${SPROUT_SHARED_CSS}"
  SPROUT_PREVIEW_HTML "${SPROUT_PREVIEW_HTML}")
string(REPLACE "/*__SPROUT_HOST_JS__*/" "${SPROUT_SHARED_HOST_JS}"
  SPROUT_PREVIEW_HTML "${SPROUT_PREVIEW_HTML}")
string(REPLACE "/*__SPROUT_UI_JS__*/" "${SPROUT_SHARED_UI_JS}"
  SPROUT_PREVIEW_HTML "${SPROUT_PREVIEW_HTML}")
set(GENERATED_RESOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/html")
file(MAKE_DIRECTORY "${GENERATED_RESOURCE_DIR}")
file(WRITE "${GENERATED_RESOURCE_DIR}/index.html" "${SPROUT_PREVIEW_HTML}")
set(SOURCE_RESOURCE_DIR "${GENERATED_RESOURCE_DIR}")
COPY_PLUGIN_RESOURCES(${PLUGIN_NAME} ${SOURCE_RESOURCE_DIR})

if(APPLE)
  add_custom_command(TARGET ${PLUGIN_NAME}_auv2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "${CMAKE_BINARY_DIR}/${PLUGIN_NAME}_assets/${PLUGIN_NAME}.component/Contents/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${SOURCE_RESOURCE_DIR}"
        "${CMAKE_BINARY_DIR}/${PLUGIN_NAME}_assets/${PLUGIN_NAME}.component/Contents/Resources"
  )

  # Lattice enables ARC globally; clap-wrapper's Objective-C++ sources use
  # manual reference counting.
  if(TARGET clap-wrapper-shared-detail)
    target_compile_options(clap-wrapper-shared-detail PRIVATE -fno-objc-arc)
  endif()
  if(TARGET ${PLUGIN_NAME}_vst3-clap-wrapper-vst3-lib)
    target_compile_options(${PLUGIN_NAME}_vst3-clap-wrapper-vst3-lib PRIVATE -fno-objc-arc)
  endif()
  if(TARGET ${PLUGIN_NAME}_auv2)
    target_compile_options(${PLUGIN_NAME}_auv2 PRIVATE -fno-objc-arc)
  endif()
endif()
