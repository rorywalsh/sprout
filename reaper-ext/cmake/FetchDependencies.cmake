# Fetches the REAPER SDK headers and the SWELL sources at configure time.
#
# Neither is vendored: the SDK licence does not allow redistribution and WDL is a
# large dependency. Both are pinned by hash so a build cannot silently change
# (plan.md T12). To update, replace the URL/hash pair in the same commit.

set(REAPER_SDK_DIR "${CMAKE_BINARY_DIR}/reaper-sdk")
file(MAKE_DIRECTORY "${REAPER_SDK_DIR}")

function(sprout_fetch_pinned url destination sha256)
  if(EXISTS "${destination}")
    file(SHA256 "${destination}" existing)
    if(existing STREQUAL sha256)
      return()
    endif()
  endif()

  message(STATUS "Downloading ${url}")
  file(DOWNLOAD "${url}" "${destination}"
    EXPECTED_HASH SHA256=${sha256}
    TLS_VERIFY ON
    STATUS status
  )

  list(GET status 0 code)
  if(NOT code EQUAL 0)
    file(REMOVE "${destination}")
    list(GET status 1 reason)
    message(FATAL_ERROR "Could not fetch ${url}: ${reason}")
  endif()
endfunction()

# REAPER v7.86 SDK headers (reaper_plugin_functions.h reports the version).
sprout_fetch_pinned(
  "https://www.reaper.fm/sdk/plugin/reaper_plugin.h"
  "${REAPER_SDK_DIR}/reaper_plugin.h"
  "e94b69bf3dd5573da6c34ac8f35af6911b302c4f79a33be424d2a8e49ba2651b"
)
sprout_fetch_pinned(
  "https://www.reaper.fm/sdk/plugin/reaper_plugin_functions.h"
  "${REAPER_SDK_DIR}/reaper_plugin_functions.h"
  "93fadf37e37793a139902d1623e0a07087f433adac13b4c8c5421e3248a42c20"
)

# WDL at a pinned commit. macOS uses SWELL; the model uses WDL's JSON parser on both
# platforms. Pinned by commit and tarball hash (plan.md T12).
set(WDL_COMMIT "7e9c721bfc2a0bd0a439f9dac60bdd2c66612b41")
set(WDL_SHA256 "404a2353e29af0e055e80e3e2e2f7966228ef16e1a80f2e6f233f4a746174b8f")

include(FetchContent)
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD)
endif()
FetchContent_Declare(wdl
  URL "https://codeload.github.com/justinfrankel/WDL/tar.gz/${WDL_COMMIT}"
  URL_HASH "SHA256=${WDL_SHA256}"
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_GetProperties(wdl)
if(NOT wdl_POPULATED)
  FetchContent_Populate(wdl)
endif()

set(WDL_SOURCE_DIR "${wdl_SOURCE_DIR}" CACHE INTERNAL "WDL source tree")

# choc brings the embedded WebView (WebView2 on Windows; WKWebView on macOS).
# Header-only; pinned to the same commit the Sprout Player plugin uses.
set(CHOC_COMMIT "ae4c54d22b53a599222c1dfaa4b4007d0ec310c7")
FetchContent_Declare(choc
  GIT_REPOSITORY https://github.com/Tracktion/choc.git
  GIT_TAG ${CHOC_COMMIT}
)
FetchContent_GetProperties(choc)
if(NOT choc_POPULATED)
  FetchContent_Populate(choc)
endif()
set(CHOC_SOURCE_DIR "${choc_SOURCE_DIR}" CACHE INTERNAL "choc source tree")
