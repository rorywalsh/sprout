#pragma once

#include <mutex>
#include <string>
#include <thread>

#include "Engine.h"
#include "lattice/LatticeProcessor.h"

class SproutPreviewProcessor : public lattice::Processor {
 public:
  SproutPreviewProcessor();
  ~SproutPreviewProcessor() override;

  void process(float** inputs, float** outputs, std::size_t blockSize) override;
  void prepareToPlay(double sampleRate, uint32_t minFrameCount,
                     uint32_t maxFrameCount) override;
  void setParameter(int paramId, double value) override;
  void onMessageFromWebView(const nlohmann::json& message) override;
  void onWebViewIsReady() override;

  nlohmann::json savePluginState() override;
  void loadPluginState(nlohmann::json state) override;

 private:
  void loadBundle(const std::string& path);
  bool loadDefaultBundle();
  bool loadSessionIfPresent(std::string* log, bool startPlayback);
  void watchSession(std::stop_token token);
  std::string sessionPath() const;
  void sendStatus(const std::string& log = {});

  sprout::preview::PreviewEngine engine_;
  std::mutex stateMutex_;
  std::string bundlePath_;
  std::jthread sessionThread_;
  std::string lastSessionContent_;
};
