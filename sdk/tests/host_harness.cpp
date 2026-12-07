#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "sprout/provider.h"

namespace {

[[noreturn]] void fail(const char* message) {
  std::fprintf(stderr, "harness failure: %s\n", message);
  std::exit(1);
}

bool isFinite(const std::vector<float>& samples) {
  for (const float sample : samples) {
    if (!std::isfinite(sample)) return false;
  }
  return true;
}

bool anyNonZero(const std::vector<float>& samples) {
  for (const float sample : samples) {
    if (sample != 0.0f) return true;
  }
  return false;
}

#if defined(SPROUT_HARNESS_EFFECT)

constexpr uint32_t kFrames = 256;

void testEffect() {
  if (sprout_provider_abi_version() != SPROUT_PROVIDER_ABI_VERSION) {
    fail("ABI version mismatch");
  }

  sprout_provider_config config = sprout_provider_config_default();
  config.sample_rate = 48000.0;
  config.max_block_size = kFrames;
  config.input_channels = 2;
  config.output_channels = 2;
  config.parameter_count = 1;

  void* instance = sprout_provider_create(&config);
  if (instance == nullptr) fail("effect create failed");

  sprout_provider_set_param(instance, 0, 0.5f);

  std::vector<float> inputLeft(kFrames, 0.25f);
  std::vector<float> inputRight(kFrames, 0.25f);
  std::vector<float> outputLeft(kFrames, 0.0f);
  std::vector<float> outputRight(kFrames, 0.0f);
  const float* input[2] = {inputLeft.data(), inputRight.data()};
  float* output[2] = {outputLeft.data(), outputRight.data()};

  sprout_effect_process(instance, input, output, kFrames);
  if (!isFinite(outputLeft) || !isFinite(outputRight)) fail("effect produced non-finite audio");
  if (!(outputLeft[0] < inputLeft[0])) fail("effect did not attenuate at the default value");

  sprout_provider_set_param(instance, 0, 1.0f);
  for (int block = 0; block < 100; ++block) {
    sprout_effect_process(instance, input, output, kFrames);
  }
  if (!(outputLeft[kFrames - 1] > inputLeft[kFrames - 1] * 3.0f)) {
    fail("effect did not reach the boosted gain");
  }

  sprout_provider_destroy(instance);
  sprout_provider_destroy(nullptr);

  sprout_provider_config bad = config;
  bad.input_channels = 1;
  if (sprout_provider_create(&bad) != nullptr) fail("effect accepted the wrong channel count");

  bad = config;
  bad.parameter_count = 0;
  if (sprout_provider_create(&bad) != nullptr) fail("effect accepted the wrong parameter count");

  bad = config;
  bad.abi_version = 0;
  if (sprout_provider_create(&bad) != nullptr) fail("effect accepted the wrong ABI version");
}

#elif defined(SPROUT_HARNESS_SOURCE)

std::vector<float> renderSource(uint64_t seed, uint32_t blockSize) {
  sprout_provider_config config = sprout_provider_config_default();
  config.sample_rate = 48000.0;
  config.max_block_size = blockSize;
  config.input_channels = 0;
  config.output_channels = 2;
  config.parameter_count = 2;
  config.seed = seed;

  void* instance = sprout_provider_create(&config);
  if (instance == nullptr) fail("source create failed");

  sprout_provider_set_param(instance, 0, 0.4f);
  sprout_provider_set_param(instance, 1, 0.7f);

  std::vector<float> leftOutput;
  std::vector<float> rightOutput;
  leftOutput.reserve(48000);
  rightOutput.reserve(48000);

  std::vector<float> left(blockSize, 0.0f);
  std::vector<float> right(blockSize, 0.0f);
  float* channels[2] = {left.data(), right.data()};

  for (;;) {
    const int more = sprout_source_process(instance, channels, blockSize);
    leftOutput.insert(leftOutput.end(), left.begin(), left.end());
    rightOutput.insert(rightOutput.end(), right.begin(), right.end());
    if (more == 0) break;
  }

  sprout_provider_destroy(instance);

  std::size_t soundingFrames = leftOutput.size();
  while (soundingFrames > 0 && leftOutput[soundingFrames - 1] == 0.0f &&
         rightOutput[soundingFrames - 1] == 0.0f) {
    soundingFrames -= 1;
  }

  std::vector<float> output(soundingFrames * 2);
  for (std::size_t frame = 0; frame < soundingFrames; ++frame) {
    output[frame] = leftOutput[frame];
    output[soundingFrames + frame] = rightOutput[frame];
  }
  return output;
}

void testSource() {
  if (sprout_provider_abi_version() != SPROUT_PROVIDER_ABI_VERSION) {
    fail("ABI version mismatch");
  }

  const std::vector<float> a = renderSource(1234, 257);
  const std::vector<float> b = renderSource(1234, 64);
  const std::vector<float> c = renderSource(9876, 257);

  if (a.empty() || b.empty() || c.empty()) fail("source produced no audio");
  if (!isFinite(a)) fail("source produced non-finite audio");
  if (!anyNonZero(a)) fail("source produced silence");
  if (a.size() != b.size()) {
    std::fprintf(stderr, "source size differs: %zu vs %zu\n", a.size(), b.size());
    fail("source output length depends on block size");
  }

  const std::size_t compareLeft = std::min(a.size() / 2, b.size() / 2);
  for (std::size_t index = 0; index < compareLeft; ++index) {
    if (a[index] != b[index] || a[a.size() / 2 + index] != b[b.size() / 2 + index]) {
      std::fprintf(stderr,
                   "source block mismatch at frame %zu: L %.9g vs %.9g, R %.9g vs %.9g\n",
                   index, a[index], b[index], a[a.size() / 2 + index],
                   b[b.size() / 2 + index]);
      fail("source output depends on block size");
    }
  }

  bool differs = false;
  const std::size_t compareSeed = std::min(a.size(), c.size());
  for (std::size_t index = 0; index < compareSeed; ++index) {
    if (a[index] != c[index]) {
      differs = true;
      break;
    }
  }
  if (!differs) fail("source ignored the seed");

  sprout_provider_config bad = sprout_provider_config_default();
  bad.sample_rate = 48000.0;
  bad.max_block_size = 256;
  bad.input_channels = 2;
  bad.output_channels = 2;
  bad.parameter_count = 2;
  if (sprout_provider_create(&bad) != nullptr) fail("source accepted input channels");

  bad.input_channels = 0;
  bad.parameter_count = 1;
  if (sprout_provider_create(&bad) != nullptr) fail("source accepted the wrong parameter count");
}

#else
#error "Define SPROUT_HARNESS_EFFECT or SPROUT_HARNESS_SOURCE"
#endif

}  // namespace

int main() {
#if defined(SPROUT_HARNESS_EFFECT)
  testEffect();
  std::puts("gain effect harness passed");
#else
  testSource();
  std::puts("donkey source harness passed");
#endif
  return 0;
}
