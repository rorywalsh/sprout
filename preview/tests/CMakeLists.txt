add_executable(sprout_preview_tests sprout_preview_tests.cpp)
target_link_libraries(sprout_preview_tests PRIVATE sprout_preview_core)
target_compile_features(sprout_preview_tests PRIVATE cxx_std_20)
target_compile_definitions(sprout_preview_tests PRIVATE
  SPROUT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/segment-jump"
  SPROUT_MUSIC_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/music-stems"
  SPROUT_PLAYLIST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/action-round-robin"
  SPROUT_CONCURRENT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/action-concurrent"
  SPROUT_COOLDOWN_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/action-cooldown"
  SPROUT_SCATTER_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/scatter-seed"
)

add_test(NAME sprout_preview_runtime COMMAND sprout_preview_tests)

# ---------------------------------------------------------------------------
# Provider registry (T104)
# ---------------------------------------------------------------------------

add_library(sprout_test_provider MODULE provider_fixture.cpp)
target_include_directories(sprout_test_provider PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include
)
target_compile_definitions(sprout_test_provider PRIVATE SPROUT_PROVIDER_BUILD)
set_target_properties(sprout_test_provider PROPERTIES
  PREFIX ""
  OUTPUT_NAME "sprout_test_provider"
)

add_library(sprout_test_provider_bad_abi MODULE provider_fixture.cpp)
target_include_directories(sprout_test_provider_bad_abi PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include
)
target_compile_definitions(sprout_test_provider_bad_abi PRIVATE
  SPROUT_PROVIDER_BUILD
  SPROUT_TEST_ABI_VERSION=2
)
set_target_properties(sprout_test_provider_bad_abi PROPERTIES
  PREFIX ""
  OUTPUT_NAME "sprout_test_provider_bad_abi"
)

add_executable(sprout_provider_registry_tests provider_registry_tests.cpp)
target_link_libraries(sprout_provider_registry_tests PRIVATE sprout_preview_core)
target_compile_features(sprout_provider_registry_tests PRIVATE cxx_std_20)
add_dependencies(sprout_provider_registry_tests
  sprout_test_provider
  sprout_test_provider_bad_abi
)
target_compile_definitions(sprout_provider_registry_tests PRIVATE
  SPROUT_TEST_PROVIDER_LIBRARY="$<TARGET_FILE:sprout_test_provider>"
  SPROUT_TEST_PROVIDER_BAD_ABI_LIBRARY="$<TARGET_FILE:sprout_test_provider_bad_abi>"
)

add_test(NAME sprout_provider_registry COMMAND sprout_provider_registry_tests)

# ---------------------------------------------------------------------------
# Provider FX + runtime parameters in the preview engine (T100)
# ---------------------------------------------------------------------------

add_executable(sprout_preview_fx_tests preview_fx_tests.cpp)
target_link_libraries(sprout_preview_fx_tests PRIVATE sprout_preview_core)
target_compile_features(sprout_preview_fx_tests PRIVATE cxx_std_20)
add_dependencies(sprout_preview_fx_tests sprout_test_provider)
target_compile_definitions(sprout_preview_fx_tests PRIVATE
  SPROUT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../conformance/fixtures/segment-jump"
  SPROUT_TEST_PROVIDER_LIBRARY="$<TARGET_FILE:sprout_test_provider>"
)
add_test(NAME sprout_preview_fx COMMAND sprout_preview_fx_tests)
