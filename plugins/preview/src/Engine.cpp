#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

#include "Wav.h"

namespace sprout::preview {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::string findAudioPath(const nlohmann::json& layer) {
  if (layer.contains("audio") && layer["audio"].is_string()) {
    return layer["audio"].get<std::string>();
  }
  if (layer.contains("playlist") && layer["playlist"].contains("items") &&
      layer["playlist"]["items"].is_array() &&
      !layer["playlist"]["items"].empty()) {
    const auto& item = layer["playlist"]["items"].front();
    if (item.contains("audio") && item["audio"].is_string()) {
      return item["audio"].get<std::string>();
    }
  }
  return {};
}

}  // namespace

bool loadBankAudio(const std::string& path, std::shared_ptr<BankAudio>& out,
                   std::string& error) {
  error.clear();
  out.reset();

  std::filesystem::path bankPath(path);
  if (std::filesystem::is_directory(bankPath)) {
    bankPath /= "bank.json";
  }
  if (!std::filesystem::exists(bankPath)) {
    error = "no bank.json at " + bankPath.string();
    return false;
  }

  std::ifstream stream(bankPath);
  if (!stream) {
    error = "could not open " + bankPath.string();
    return false;
  }

  nlohmann::json root;
  try {
    stream >> root;
  } catch (const std::exception& exception) {
    error = "could not parse " + bankPath.string() + ": " + exception.what();
    return false;
  }

  if (!root.contains("events") || !root["events"].is_array() ||
      root["events"].empty()) {
    error = bankPath.string() + " has no events";
    return false;
  }

  const nlohmann::json* event = nullptr;
  for (const auto& candidate : root["events"]) {
    if (candidate.value("type", "") == "timeline") {
      event = &candidate;
      break;
    }
  }
  if (event == nullptr) event = &root["events"].front();
  if (!event->contains("layers") || !(*event)["layers"].is_array() ||
      (*event)["layers"].empty()) {
    error = "the event has no layers";
    return false;
  }

  auto bank = std::make_shared<BankAudio>();
  bank->name = event->value("name", root.value("name", "Sprout event"));
  bank->bundlePath = bankPath.string();
  bank->defaultCrossfadeSec =
      std::clamp(event->value("defaultCrossfadeSec", 0.05), 0.0, 10.0);
  bank->startSegmentId = event->value("startSegmentId", "");

  if (event->contains("segments") && (*event)["segments"].is_array()) {
    for (const auto& segmentJson : (*event)["segments"]) {
      Segment segment;
      segment.id = segmentJson.value("id", "");
      segment.name = segmentJson.value("name", segment.id);
      segment.start = segmentJson.value("start", 0.0);
      segment.end = segmentJson.value("end", 0.0);
      segment.loop = segmentJson.value("loop", false);
      if (!segment.id.empty() && segment.end > segment.start) {
        bank->segments.push_back(std::move(segment));
      }
    }
  }

  std::string audioRelative;
  for (const auto& layer : (*event)["layers"]) {
    audioRelative = findAudioPath(layer);
    if (!audioRelative.empty()) break;
  }
  if (audioRelative.empty()) {
    error = "the event has no audio layer";
    return false;
  }

  std::filesystem::path audioPath(audioRelative);
  if (audioPath.is_relative()) audioPath = bankPath.parent_path() / audioPath;

  WavData wav;
  if (!readWav(audioPath.string(), wav, error)) return false;
  bank->samples = std::move(wav.samples);
  bank->channels = wav.channels;
  bank->sampleRate = wav.sampleRate;

  if (bank->segments.empty()) {
    Segment segment;
    segment.id = "all";
    segment.name = bank->name;
    segment.start = 0;
    segment.end = bank->duration();
    segment.loop = true;
    bank->segments.push_back(std::move(segment));
  }

  const double duration = bank->duration();
  for (auto& segment : bank->segments) {
    segment.start = std::clamp(segment.start, 0.0, duration);
    segment.end = std::clamp(segment.end, 0.0, duration);
    if (segment.end <= segment.start) segment.end = duration;
  }
  std::sort(bank->segments.begin(), bank->segments.end(),
            [](const Segment& left, const Segment& right) {
              return left.start < right.start;
            });

  if (bank->startSegmentId.empty()) bank->startSegmentId = bank->segments.front().id;
  if (bank->segmentIndex(bank->startSegmentId) < 0) {
    bank->startSegmentId = bank->segments.front().id;
  }

  out = std::move(bank);
  return true;
}

void PreviewEngine::prepare(double sampleRate) {
  hostSampleRate_ = sampleRate > 0 ? sampleRate : 48000;
}

bool PreviewEngine::loadBundle(const std::string& path, std::string& error) {
  std::shared_ptr<BankAudio> bank;
  if (!loadBankAudio(path, bank, error)) return false;

  std::atomic_store_explicit(&bank_,
                             std::shared_ptr<const BankAudio>(bank),
                             std::memory_order_release);
  activeSegmentIndex_.store(bank->segmentIndex(bank->startSegmentId));
  bankChanged_.store(true);
  startRequested_.store(false);
  stopRequested_.store(false);
  jumpRequested_.store(false);
  playing_.store(false);
  return true;
}

void PreviewEngine::start() {
  pendingStartSegment_.store(-1);
  startRequested_.store(true);
}

void PreviewEngine::start(const std::string& segmentId) {
  const auto bank = bankSnapshot();
  const int segmentIndex = bank ? bank->segmentIndex(segmentId) : -1;
  pendingStartSegment_.store(segmentIndex);
  startRequested_.store(true);
}

void PreviewEngine::stop() {
  stopRequested_.store(true);
}

void PreviewEngine::jump(const std::string& segmentId) {
  const auto bank = bankSnapshot();
  if (!bank) return;
  const int segmentIndex = bank->segmentIndex(segmentId);
  if (segmentIndex < 0) return;
  pendingSegment_.store(segmentIndex);
  jumpRequested_.store(true);
}

std::shared_ptr<const BankAudio> PreviewEngine::bankSnapshot() const {
  return std::atomic_load_explicit(&bank_, std::memory_order_acquire);
}

void PreviewEngine::startRequestedVoice(int segmentIndex) {
  const auto bank = bankSnapshot();
  if (!bank || segmentIndex < 0 ||
      segmentIndex >= static_cast<int>(bank->segments.size())) {
    return;
  }

  voices_[0] = Voice{};
  voices_[1] = Voice{};
  voices_[0].active = true;
  voices_[0].segmentIndex = segmentIndex;
  voices_[0].position = bank->segments[static_cast<std::size_t>(segmentIndex)].start;
  activeVoice_ = 0;
  activeSegmentIndex_.store(segmentIndex);
  playing_.store(true);
}

void PreviewEngine::startJump(int segmentIndex) {
  const auto bank = bankSnapshot();
  if (!bank || segmentIndex < 0 ||
      segmentIndex >= static_cast<int>(bank->segments.size())) {
    return;
  }
  if (activeVoice_ < 0 || !voices_[activeVoice_].active) {
    startRequestedVoice(segmentIndex);
    return;
  }

  const Segment& target = bank->segments[static_cast<std::size_t>(segmentIndex)];
  const double targetDuration = target.end - target.start;
  const double fade = std::max(
      0.0, std::min(bank->defaultCrossfadeSec, targetDuration));

  const int outgoingIndex = activeVoice_;
  const int incomingIndex = 1 - outgoingIndex;

  voices_[outgoingIndex].fadingIn = false;
  voices_[outgoingIndex].fadingOut = fade > 0.0;
  voices_[outgoingIndex].fadeElapsed = 0;
  voices_[outgoingIndex].fadeTotal = fade;

  Voice& incoming = voices_[incomingIndex];
  incoming = Voice{};
  incoming.active = true;
  incoming.segmentIndex = segmentIndex;
  incoming.position = target.start;
  incoming.fadingIn = fade > 0.0;
  incoming.fadeElapsed = 0;
  incoming.fadeTotal = fade;

  activeVoice_ = incomingIndex;
  activeSegmentIndex_.store(segmentIndex);
  playing_.store(true);
}

void PreviewEngine::render(float** outputs, std::size_t frames) {
  for (std::size_t frame = 0; frame < frames; frame += 1) {
    outputs[0][frame] = 0.0f;
    if (outputs[1] != nullptr) outputs[1][frame] = 0.0f;
  }

  if (bankChanged_.exchange(false)) {
    voices_[0] = Voice{};
    voices_[1] = Voice{};
    activeVoice_ = -1;
    playing_.store(false);
    const auto changed = bankSnapshot();
    activeSegmentIndex_.store(
        changed ? changed->segmentIndex(changed->startSegmentId) : -1);
  }
  if (stopRequested_.exchange(false)) {
    voices_[0] = Voice{};
    voices_[1] = Voice{};
    activeVoice_ = -1;
    playing_.store(false);
  }
  if (startRequested_.exchange(false)) {
    const auto bank = bankSnapshot();
    if (bank) {
      int segmentIndex = pendingStartSegment_.exchange(-1);
      if (segmentIndex < 0) segmentIndex = bank->segmentIndex(bank->startSegmentId);
      startRequestedVoice(segmentIndex);
    }
  }
  if (jumpRequested_.exchange(false)) {
    startJump(pendingSegment_.load());
  }

  const auto bank = bankSnapshot();
  if (!bank || frames == 0) {
    playing_.store(false);
    return;
  }

  const int totalFrames =
      bank->channels > 0
          ? static_cast<int>(bank->samples.size() /
                             static_cast<std::size_t>(bank->channels))
          : 0;
  if (totalFrames <= 0) {
    playing_.store(false);
    return;
  }

  const double step = 1.0 / hostSampleRate_;
  bool anyActive = false;

  for (Voice& voice : voices_) {
    if (!voice.active || voice.segmentIndex < 0 ||
        voice.segmentIndex >= static_cast<int>(bank->segments.size())) {
      voice.active = false;
      continue;
    }
    anyActive = true;

    const Segment segment = bank->segments[static_cast<std::size_t>(voice.segmentIndex)];
    for (std::size_t frame = 0; frame < frames; frame += 1) {
      if (!voice.active || voice.position >= segment.end) {
        if (segment.loop && segment.end > segment.start) {
          voice.position = segment.start;
        } else {
          voice.active = false;
          break;
        }
      }

      double gain = 1.0;
      if (voice.fadeTotal > 0.0 && (voice.fadingIn || voice.fadingOut)) {
        const double progress =
            std::clamp(voice.fadeElapsed / voice.fadeTotal, 0.0, 1.0);
        gain = voice.fadingIn ? std::sin(progress * kPi * 0.5)
                              : std::cos(progress * kPi * 0.5);
      }

      const double sourcePosition = voice.position * bank->sampleRate;
      const auto frame0 = static_cast<std::size_t>(std::max(0.0, sourcePosition));
      if (frame0 >= static_cast<std::size_t>(totalFrames)) {
        voice.active = false;
        break;
      }
      const auto frame1 =
          std::min(frame0 + 1, static_cast<std::size_t>(totalFrames - 1));
      const float fraction = static_cast<float>(sourcePosition - frame0);

      float left = 0.0f;
      float right = 0.0f;
      if (bank->channels == 1) {
        const float sample =
            bank->samples[frame0] * (1.0f - fraction) +
            bank->samples[frame1] * fraction;
        left = sample;
        right = sample;
      } else {
        const std::size_t index0 = frame0 * 2;
        const std::size_t index1 = frame1 * 2;
        left = bank->samples[index0] * (1.0f - fraction) +
               bank->samples[index1] * fraction;
        right = bank->samples[index0 + 1] * (1.0f - fraction) +
                bank->samples[index1 + 1] * fraction;
      }

      outputs[0][frame] += static_cast<float>(gain) * left;
      if (outputs[1] != nullptr) {
        outputs[1][frame] += static_cast<float>(gain) * right;
      }

      voice.position += step;
      if (voice.fadeTotal > 0.0 && (voice.fadingIn || voice.fadingOut)) {
        voice.fadeElapsed += step;
        if (voice.fadeElapsed >= voice.fadeTotal) {
          if (voice.fadingOut) {
            voice.active = false;
            break;
          }
          voice.fadingIn = false;
        }
      }
    }
  }

  if (!anyActive) playing_.store(false);
}

nlohmann::json PreviewEngine::statusJson() const {
  const auto bank = bankSnapshot();
  nlohmann::json status;
  status["loaded"] = bank != nullptr;
  status["playing"] = playing_.load();
  if (!bank) return status;

  status["event"] = bank->name;
  status["bundle"] = bank->bundlePath;
  status["defaultCrossfadeSec"] = bank->defaultCrossfadeSec;
  status["activeSegment"] = "";
  const int activeIndex = activeSegmentIndex_.load();
  if (activeIndex >= 0 &&
      activeIndex < static_cast<int>(bank->segments.size())) {
    status["activeSegment"] = bank->segments[static_cast<std::size_t>(activeIndex)].id;
  }

  status["segments"] = nlohmann::json::array();
  for (const auto& segment : bank->segments) {
    status["segments"].push_back(
        {{"id", segment.id},
         {"name", segment.name},
         {"start", segment.start},
         {"end", segment.end},
         {"loop", segment.loop}});
  }
  return status;
}

}  // namespace sprout::preview
