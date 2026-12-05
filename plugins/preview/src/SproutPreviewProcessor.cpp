#include "SproutPreviewProcessor.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>

namespace {

void trace(const std::string& text) {
  std::ofstream stream("/tmp/sprout-preview.log", std::ios::app);
  stream << text << '\n';
}

}  // namespace

pluginType* LatticeProcessorPluginFactory::createPlugin(const clap_host* host) {
  auto* processor = new SproutPreviewProcessor();
  return new pluginType(host, *processor);
}

SproutPreviewProcessor::SproutPreviewProcessor() : Processor() {
  trace("constructor");
  addAudioPortsConfig("Stereo", "2", "2");
  setEditorSize(620, 520);
  setEditorBackgroundColour("#1f2428");
}

void SproutPreviewProcessor::process(float** /*inputs*/, float** outputs,
                                     std::size_t blockSize) {
  engine_.render(outputs, blockSize);
}

void SproutPreviewProcessor::prepareToPlay(double sampleRate,
                                           uint32_t /*minFrameCount*/,
                                           uint32_t /*maxFrameCount*/) {
  engine_.prepare(sampleRate);
}

void SproutPreviewProcessor::setParameter(int /*paramId*/, double /*value*/) {}

void SproutPreviewProcessor::loadBundle(const std::string& path) {
  trace("loadBundle: " + path);
  std::string error;
  if (!engine_.loadBundle(path, error)) {
    trace("loadBundle failed: " + error);
    sendStatus(error);
    return;
  }
  bundlePath_ = path;
  trace("loadBundle ok: " + path);
  sendStatus("Loaded " + path);
}

bool SproutPreviewProcessor::loadDefaultBundle() {
  const char* fromEnvironment = std::getenv("SPROUT_PREVIEW_BUNDLE");
  if (fromEnvironment != nullptr && fromEnvironment[0] != '\0') {
    trace("default from env: " + std::string(fromEnvironment));
    loadBundle(fromEnvironment);
    return true;
  }
#ifdef SPROUT_PREVIEW_DEFAULT_BUNDLE
  if (SPROUT_PREVIEW_DEFAULT_BUNDLE[0] != '\0') {
    trace("default compiled: " + std::string(SPROUT_PREVIEW_DEFAULT_BUNDLE));
    loadBundle(SPROUT_PREVIEW_DEFAULT_BUNDLE);
    return true;
  }
#endif
  trace("no default bundle");
  return false;
}

void SproutPreviewProcessor::sendStatus(const std::string& log) {
  const auto status = engine_.statusJson();
  trace("sendStatus: loaded=" + std::to_string(status.value("loaded", false)) +
        " event=" + status.value("event", "") + " log=" + log);
  nlohmann::json message;
  message["command"] = "status";
  message["data"] = status;
  message["data"]["bundle"] =
      bundlePath_.empty() ? message["data"].value("bundle", "") : bundlePath_;
  message["log"] = log;
  sendWebViewMessage(std::move(message));
}

void SproutPreviewProcessor::onMessageFromWebView(
    const nlohmann::json& rawMessage) {
  // Lattice forwards the JavaScript arguments as an array. The examples use
  // j.at(0); accept an object too so a future host-side sender can use either.
  nlohmann::json message = rawMessage;
  if (message.is_array()) {
    if (message.empty()) {
      trace("onMessageFromWebView: empty array");
      return;
    }
    message = message.front();
  }
  if (!message.is_object()) {
    trace("onMessageFromWebView: non-object payload");
    return;
  }

  const std::string command = message.value("command", "");
  trace("onMessageFromWebView: " + command);

  if (command == "loadBundle") {
    loadBundle(message.value("path", ""));
    return;
  }
  if (command == "start") {
    engine_.start();
    sendStatus("Playing");
    return;
  }
  if (command == "stop") {
    engine_.stop();
    sendStatus("Stopped");
    return;
  }
  if (command == "jump") {
    engine_.jump(message.value("segment", ""));
    sendStatus("Jump");
    return;
  }
  if (command == "loadDefault") {
    if (!loadDefaultBundle()) {
      sendStatus("No default bundle is configured.");
    }
    return;
  }
  if (command == "status") {
    if (bundlePath_.empty()) loadDefaultBundle();
    sendStatus();
    return;
  }

  sendStatus("Unknown command: " + command);
}

void SproutPreviewProcessor::onWebViewIsReady() {
  trace("onWebViewIsReady, bundlePath=" + bundlePath_);
  if (bundlePath_.empty() && loadDefaultBundle()) return;
  sendStatus();
}

nlohmann::json SproutPreviewProcessor::savePluginState() {
  return {{"bundle", bundlePath_}};
}

void SproutPreviewProcessor::loadPluginState(nlohmann::json state) {
  if (state.contains("bundle") && state["bundle"].is_string()) {
    loadBundle(state["bundle"].get<std::string>());
  }
}
