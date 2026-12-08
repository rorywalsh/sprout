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

#elif defined(SPROUT_HARNESS_MULTI_FILTER)

constexpr uint32_t kMultiFilterFrames = 512;
constexpr double kMultiFilterSampleRate = 48000.0;

void* createMultiFilter() {
  sprout_provider_config config = sprout_provider_config_default();
  config.sample_rate = kMultiFilterSampleRate;
  config.max_block_size = kMultiFilterFrames;
  config.input_channels = 2;
  config.output_channels = 2;
  config.parameter_count = 4;

  void* instance = sprout_provider_create(&config);
  if (instance == nullptr) fail("multi-filter create failed");
  return instance;
}

double renderTone(void* instance, double frequency, int blocks) {
  std::vector<float> inputLeft(kMultiFilterFrames, 0.0f);
  std::vector<float> inputRight(kMultiFilterFrames, 0.0f);
  std::vector<float> outputLeft(kMultiFilterFrames, 0.0f);
  std::vector<float> outputRight(kMultiFilterFrames, 0.0f);
  const float* input[2] = {inputLeft.data(), inputRight.data()};
  float* output[2] = {outputLeft.data(), outputRight.data()};

  const double step = 2.0 * 3.14159265358979323846 * frequency / kMultiFilterSampleRate;
  double phase = 0.0;
  double sum = 0.0;

  for (int block = 0; block < blocks; ++block) {
    for (uint32_t frame = 0; frame < kMultiFilterFrames; ++frame) {
      const float sample = (float)(0.5 * std::sin(phase));
      inputLeft[frame] = sample;
      inputRight[frame] = sample;
      phase += step;
    }

    sprout_effect_process(instance, input, output, kMultiFilterFrames);

    if (block + 1 == blocks) {
      for (uint32_t frame = 0; frame < kMultiFilterFrames; ++frame) {
        const double left = outputLeft[frame];
        const double right = outputRight[frame];
        if (!std::isfinite(left) || !std::isfinite(right)) {
          fail("multi-filter produced non-finite audio");
        }
        sum += left * left + right * right;
      }
    }
  }

  return std::sqrt(sum / (2.0 * kMultiFilterFrames));
}

void testMultiFilter() {
  if (sprout_provider_abi_version() != SPROUT_PROVIDER_ABI_VERSION) {
    fail("ABI version mismatch");
  }

  const double inputRms = 0.5 / std::sqrt(2.0);

  void* lowPass = createMultiFilter();
  sprout_provider_set_param(lowPass, 0, 0.0f);  // high-pass 20 Hz
  sprout_provider_set_param(lowPass, 1, 0.1f);
  sprout_provider_set_param(lowPass, 2, 0.2f);  // low-pass ~500 Hz
  sprout_provider_set_param(lowPass, 3, 0.1f);
  const double highTone = renderTone(lowPass, 5000.0, 20);
  sprout_provider_destroy(lowPass);
  if (!(highTone < inputRms * 0.1)) fail("low-pass did not attenuate a high tone");

  void* highPass = createMultiFilter();
  sprout_provider_set_param(highPass, 0, 0.8f);  // high-pass ~800 Hz
  sprout_provider_set_param(highPass, 1, 0.1f);
  sprout_provider_set_param(highPass, 2, 1.0f);  // low-pass 20 kHz
  sprout_provider_set_param(highPass, 3, 0.1f);
  const double lowTone = renderTone(highPass, 50.0, 20);
  sprout_provider_destroy(highPass);
  if (!(lowTone < inputRms * 0.1)) fail("high-pass did not attenuate a low tone");

  void* passBand = createMultiFilter();
  sprout_provider_set_param(passBand, 0, 0.0f);
  sprout_provider_set_param(passBand, 1, 0.1f);
  sprout_provider_set_param(passBand, 2, 1.0f);
  sprout_provider_set_param(passBand, 3, 0.1f);
  const double midTone = renderTone(passBand, 1000.0, 20);
  sprout_provider_destroy(passBand);
  if (!(midTone > inputRms * 0.5)) fail("multi-filter rejected a pass-band tone");

  sprout_provider_config bad = sprout_provider_config_default();
  bad.sample_rate = kMultiFilterSampleRate;
  bad.max_block_size = kMultiFilterFrames;
  bad.input_channels = 1;
  bad.output_channels = 2;
  bad.parameter_count = 4;
  if (sprout_provider_create(&bad) != nullptr) {
    fail("multi-filter accepted the wrong channel count");
  }

  bad.input_channels = 2;
  bad.parameter_count = 3;
  if (sprout_provider_create(&bad) != nullptr) {
    fail("multi-filter accepted the wrong parameter count");
  }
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
#elif defined(SPROUT_HARNESS_MULTI_FILTER)
  testMultiFilter();
  std::puts("multi-filter harness passed");
#else
  testSource();
  std::puts("donkey source harness passed");
#endif
  return 0;
}
