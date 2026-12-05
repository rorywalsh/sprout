add_executable(sprout_preview_tests sprout_preview_tests.cpp)
target_link_libraries(sprout_preview_tests PRIVATE sprout_preview_core)
target_compile_features(sprout_preview_tests PRIVATE cxx_std_20)
target_compile_definitions(sprout_preview_tests PRIVATE
  SPROUT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../../conformance/fixtures/segment-jump"
  SPROUT_MUSIC_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../../conformance/fixtures/music-stems"
)

add_test(NAME sprout_preview_runtime COMMAND sprout_preview_tests)
