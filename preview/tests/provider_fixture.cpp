// Minimal native provider used by the registry tests. It implements the full
// C ABI so the loader can probe it, and can be built with a deliberately wrong
// ABI version to exercise the mismatch path.

#include <cmath>
#include <cstdint>
#include <cstring>

#include "sprout/provider.h"

#ifndef SPROUT_TEST_ABI_VERSION
#define SPROUT_TEST_ABI_VERSION SPROUT_PROVIDER_ABI_VERSION
#endif

namespace {

struct TestInstance {
  double sampleRate = 48000;
  double phase = 0;
  float gain = 1;
  int remainingFrames = 4800;
};

}  // namespace

extern "C" {

SPROUT_PROVIDER_API uint32_t sprout_provider_abi_version(void) {
  return SPROUT_TEST_ABI_VERSION;
}

SPROUT_PROVIDER_API void* sprout_provider_create(
    const sprout_provider_config* config) {
  if (config == nullptr) return nullptr;
  if (config->abi_version != SPROUT_PROVIDER_ABI_VERSION) return nullptr;
  if (config->sample_rate <= 0) return nullptr;
  auto* instance = new TestInstance();
  instance->sampleRate = config->sample_rate;
  instance->remainingFrames =
      static_cast<int>(config->sample_rate > 0 ? config->sample_rate / 10 : 0);
  return instance;
}

SPROUT_PROVIDER_API void sprout_provider_set_param(void* instance,
                                                   uint32_t index,
                                                   float value) {
  if (instance == nullptr || index != 0) return;
  auto* test = static_cast<TestInstance*>(instance);
  test->gain = value < 0 ? 0 : (value > 1 ? 1 : value);
}

SPROUT_PROVIDER_API void sprout_provider_destroy(void* instance) {
  delete static_cast<TestInstance*>(instance);
}

SPROUT_PROVIDER_API void sprout_effect_process(void* instance,
                                               const float* const* input,
                                               float* const* output,
                                               uint32_t frames) {
  auto* test = static_cast<TestInstance*>(instance);
  if (test == nullptr || input == nullptr || output == nullptr) return;
  for (uint32_t channel = 0; channel < 2; channel += 1) {
    if (input[channel] == nullptr || output[channel] == nullptr) continue;
    for (uint32_t frame = 0; frame < frames; frame += 1) {
      output[channel][frame] = input[channel][frame] * test->gain;
    }
  }
}

SPROUT_PROVIDER_API int sprout_source_process(void* instance,
                                              float* const* output,
                                              uint32_t frames) {
  auto* test = static_cast<TestInstance*>(instance);
  if (test == nullptr || output == nullptr) return 0;
  const double step = 2.0 * 3.14159265358979323846 * 220.0 / test->sampleRate;
  for (uint32_t frame = 0; frame < frames; frame += 1) {
    const float sample = static_cast<float>(std::sin(test->phase) * 0.1);
    for (uint32_t channel = 0; channel < 2; channel += 1) {
      if (output[channel] != nullptr) output[channel][frame] = sample;
    }
    test->phase += step;
  }
  test->remainingFrames -= static_cast<int>(frames);
  return test->remainingFrames > 0 ? 1 : 0;
}

}  // extern "C"
